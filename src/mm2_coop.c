/* Simultaneous players share one native world; only player-owned RAM is projected. */
#include "mm2_coop.h"
#include "mm2_bp.h"
#include "mm2_proto.h"
#include "mm2_weapons.h"
#include "cyc_host_extras.h"
#include "logical_input.h"
#include "mod_runtime.h"
#include "mod_savestate.h"
#include "cyc_render.h"
#include "cyc_video.h"
#include <stdio.h>
#include <string.h>

enum { PLAYER_BYTES = 512, MAX_PERSONAL = 768 };
typedef struct {
    uint8_t ram[MAX_PERSONAL], held, previous;
    uint8_t chr[256];
} Player;
typedef struct {
    char magic[4];
    uint8_t initialized, stage, current, pad;
    uint8_t roster, reserved[7];
    Player players[2];
    uint64_t updates, failures;
} Coop;
static Coop C;
static int s_on, s_inside;
static int s_view;
static int s_roster;
static uint16_t s_addr[MAX_PERSONAL];
static int s_count;
static uint16_t s_index[2048];
static int s_drawn;
uint8_t mm2_world_prg_byte(int bank, unsigned short addr);
bool mm2_world_init(void);
bool mm2_world_ready(void);

int mm2_coop_enabled(void) { return s_on; }
int mm2_coop_seat(void) { return s_on ? C.current : 0; }
int mm2_coop_character(int seat) { return s_roster ^ (seat&1); }
static void addresses(void) {
    if (s_count) return;
    /* Named player fields only: camera, RNG, stage, checkpoints, unlocks,
     * lives and E-tanks are deliberately outside this domain. */
    static const uint8_t zp[] = {0x23,0x25,0x27,0x2C,0x30,0x31,0x35,0x36,
        0x3B,0x3C,0x3D,0x3E,0x3F,0x40,0x42,0x43,0x44,0x45,0x46,0x4B,
        0x4F,0x50,0x9C,0x9D,0x9E,0x9F,0xA0,0xA1,0xA2,0xA3,0xA4,0xA5,0xA6,
        0xA9,0xAB,0xAC,0xF9,0xFB};
    for (int i=0;i<sizeof zp;i++) s_addr[s_count++]=zp[i];
    for (int base=0x400;base<=0x6E0;base+=0x20) {
        if (base>=0x500 && base<0x600) continue;
        for (int slot=0;slot<16;slot++) if(slot!=1) s_addr[s_count++]=(uint16_t)(base+slot);
    }
    for (int a=0x590;a<0x5A6;a++) s_addr[s_count++]=(uint16_t)a;
    for (int a=A_palette+0x11;a<A_palette+0x14;a++) s_addr[s_count++]=(uint16_t)a;
    for(int i=0;i<s_count;i++)s_index[s_addr[i]]=(uint16_t)(i+1);
}
int mm2_coop_read(int seat,uint16_t addr) {
    if(addr>=2048 || seat<0 || seat>1)return 0;
    int i=s_index[addr];return C.initialized && i?C.players[seat].ram[i-1]:RAM(addr);
}
int mm2_coop_native_chr(uint16_t addr,uint8_t value) {
    if(!s_on || C.current!=1 || addr<0x900 || addr>=0xA00)return 0;
    C.players[1].chr[addr-0x900]=value;return 1;
}
uint32_t mm2_coop_color(int seat,int palette,int index,int flags) {
    int weapon=mm2_coop_read(seat,Z_weapon);
    if(flags&8)return mm2_proto_color_values(palette,index,weapon,mm2_charge_counter_for(seat),
        cyc_render_color_value((uint8_t)mm2_coop_read(seat,A_palette+0x12)),
        cyc_render_color_value((uint8_t)mm2_coop_read(seat,A_palette+0x13)));
    if(flags&16)return mm2_proto_effect_color(palette,index);
    if(palette==0 && index) return cyc_render_color_value((uint8_t)mm2_coop_read(seat,(uint16_t)(A_palette+0x10+index)));
    return cyc_render_color(16+palette*4+index);
}
int mm2_coop_view_mode(void) {return s_view;}
static void capture(Player *p) {
    for (int i=0;i<s_count;i++) p->ram[i]=RAM(s_addr[i]);
}
static void project(const Player *p) {
    for (int i=0;i<s_count;i++) POKE(s_addr[i],p->ram[i]);
}
static uint8_t reverse(uint8_t x) {
    x=(uint8_t)((x>>4)|(x<<4));x=(uint8_t)(((x&0xCC)>>2)|((x&0x33)<<2));
    return (uint8_t)(((x&0xAA)>>1)|((x&0x55)<<1));
}
static void controls(Player *p) {
    uint8_t held=p->held;
    POKE(Z_joy_held,held);POKE(Z_joy_edge,p->previous);
    POKE(Z_joy_new,(uint8_t)(held&~p->previous));
    p->previous=held;
}
static void restore_ram(const uint8_t saved[2048],int sounds) {
    uint8_t tracks[16];int begin=saved[0x66],end=RAM(0x66);
    if (sounds && begin<=end && end<=16) memcpy(tracks,mm2_bp_ram+0x580,16);
    else end=begin;
    for(int i=0;i<2048;i++) if(RAM((uint16_t)i)!=saved[i]) POKE((uint16_t)i,saved[i]);
    if(end>begin) {
        for(int i=begin;i<end;i++)POKE((uint16_t)(0x580+i),tracks[i]);
        POKE(0x66,(uint8_t)end);
    }
}
static int player_call(uint16_t routine,CycModRegs *regs,int projectile_view) {
    if(!cyc_mod_isolate_begin())return 0;
    if(projectile_view) {
        int x=(RAM(A_obj_screen)<<8)|RAM(A_obj_x),cam=x-128;
        int left=RAM(0x14)*256,right=(RAM(0x15)+1)*256-256;
        if(cam<left)cam=left;if(cam>right)cam=right;
        POKE(Z_screen_id,(uint8_t)(cam>>8));POKE(Z_scroll_x,(uint8_t)cam);
    }
    int ok=cyc_mod_call(routine,regs);
    uint8_t result[MAX_PERSONAL],sound[16];int count=0;
    if(ok) {
        for(int i=0;i<s_count;i++)result[i]=RAM(s_addr[i]);
        count=RAM(0x66);memcpy(sound,mm2_bp_ram+0x580,16);
    }
    cyc_mod_isolate_end();
    /* Native terrain queries switch MMC1 banks. Their device effects remain
     * in the scratch machine; only the personal result and sound requests
     * cross this boundary. Never commit the native caller's stack or world. */
    if(ok) {
        for(int i=0;i<s_count;i++)POKE(s_addr[i],result[i]);
        if(count>=RAM(0x66) && count<=16) {
            for(int i=RAM(0x66);i<count;i++)POKE((uint16_t)(0x580+i),sound[i]);
            POKE(0x66,(uint8_t)count);
        }
    }
    return ok;
}
int mm2_coop_dispatch(void) {
    if (!s_on || s_inside || cyc_mod_isolated()) return 0;
    addresses();
    if (RAM(Z_status)<3 || RAM(Z_status)>10 || RAM(Z_time_stopper) || RAM(Z_scroll_dir)) return 0;
    if (!C.initialized || C.stage!=RAM(Z_stage)) {
        C.initialized=1;C.stage=RAM(Z_stage);
        capture(&C.players[1]);
        size_t n=0;const uint8_t *chr=cyc_chr_ram(&n);
        if(chr && n>=0xA00)memcpy(C.players[1].chr,chr+0x900,256);
        if (cyc_mod_isolate_begin()) {
            int x=(RAM(A_obj_screen)<<8)|RAM(A_obj_x); x+=24;
            POKE(A_obj_screen,(uint8_t)(x>>8));POKE(A_obj_x,(uint8_t)x);
            for (int slot=2;slot<16;slot++) POKE((uint16_t)(A_obj_flag+slot),0);
            capture(&C.players[1]);cyc_mod_isolate_end();
        }
    }
    uint8_t saved[2048];memcpy(saved,mm2_bp_ram,sizeof saved);
    CycModRegs regs,original;cyc_mod_regs(&original);regs=original;
    s_inside=1;C.current=1;
    project(&C.players[1]);controls(&C.players[1]);
    mm2_slide_select_context();
    mm2_weapons_dispatch();
    if(mm2_bp_player_feature(1))mm2_charge_dispatch();
    int handled=mm2_bp_player_feature(0)?mm2_slide_dispatch():0;
    unsigned bullets=0;for(int s=2;s<=4;s++)if(RAM((uint16_t)(A_obj_flag+s))&OBJ_EXISTS)bullets|=1u<<s;
    if(mm2_proto_enabled() && !RAM(Z_weapon) && !mm2_proto_shot_available())
        POKE(Z_joy_new,(uint8_t)(RAM(Z_joy_new)&~BTN_B));
    int ok=handled || player_call(0x84F9,&regs,0);
    if(mm2_proto_enabled() && !RAM(Z_weapon))for(int s=2;s<=4;s++)
        if(!(bullets&(1u<<s)) && (RAM((uint16_t)(A_obj_flag+s))&OBJ_EXISTS) && !mm2_charge_kind(s))
            POKE((uint16_t)(A_obj_y+s),(uint8_t)(RAM((uint16_t)(A_obj_y+s))+3));
    if(mm2_bp_player_feature(0))mm2_slide_after_run();
    if(mm2_bp_player_feature(1))mm2_charge_after_run();
    /* Run only the personal projectile pool, not enemies or the frame loop. */
    if(ok && (mm2_world_ready() || mm2_world_init())) {
        uint16_t trajectory=(uint16_t)(mm2_world_prg_byte(14,0x8188)|(mm2_world_prg_byte(14,0x8189)<<8));
        ok=player_call(trajectory,&regs,1);
    }
    if (ok) {capture(&C.players[1]);C.updates++;} else C.failures++;
    restore_ram(saved,1);C.current=0;s_inside=0;
    mm2_slide_select_context();cyc_mod_set_regs(&original);
    return 0; /* P1 retains the natural, timed native update. */
}
static void input(void *ctx,uint8_t b[2]) {
    (void)ctx;(void)b;
    for(int i=0;i<2;i++)C.players[i].held=reverse(nes_input_seat(i+1));
    if(s_on) {
        C.current=1;const CycHostExtras *w=mm2_weapons_extras();w->input(w->ctx,b);C.current=0;
    }
}
static void frame_begin(void *ctx) {
    (void)ctx;s_drawn=0;
    if(s_on && C.initialized && C.stage!=RAM(Z_stage)) {C.initialized=0;mm2_coop_view_reset();}
    if(s_on && s_view)cyc_video_request_width(s_view==1?640:320);
}
void mm2_coop_draw(void) {
    if(!s_on || !C.initialized || s_drawn || s_inside || cyc_mod_isolated())return;
    s_drawn=1;s_inside=1;
    uint8_t saved[2048];memcpy(saved,mm2_bp_ram,sizeof saved);
    CycModRegs original;cyc_mod_regs(&original);
    C.current=1;project(&C.players[1]);
    for(int obj=0;obj<16;obj++) {
        if(obj==1)continue; /* the native boss slot is shared */
        if(!(RAM((uint16_t)(A_obj_flag+obj))&OBJ_EXISTS))continue;
        uint8_t oam[256];int n=0;CycModRegs r=original;
        if(!cyc_mod_isolate_begin()){C.failures++;break;}
        POKE(0x06,0);POKE(Z_sprite_slot,(uint8_t)obj);
        int world=(RAM((uint16_t)(A_obj_screen+obj))<<8)|RAM((uint16_t)(A_obj_x+obj));
        int drawcam=world-128;
        POKE(Z_screen_id,(uint8_t)(drawcam>>8));POKE(Z_scroll_x,(uint8_t)drawcam);
        int ok=cyc_mod_call(0xCDE7,&r);
        if(ok){n=RAM(0x06)/4;memcpy(oam,mm2_bp_ram+A_oam,sizeof oam);capture(&C.players[1]);}
        cyc_mod_isolate_end();project(&C.players[1]);
        if(!ok){C.failures++;continue;}
        int x=(RAM((uint16_t)(A_obj_screen+obj))<<8)|RAM((uint16_t)(A_obj_x+obj));
        if(obj==0 && mm2_proto_extra(0,bp_rel_x(x)))continue;
        if(obj && mm2_charge_kind(obj) && mm2_charge_extra(obj,bp_rel_x(x)))continue;
        BP_SET_OBJECT(obj);
        for(int i=0;i<n;i++) {
            int tile=oam[i*4+1],key=-1;
            if(tile>=0x90 && tile<0xA0) {
                key=1088+tile-0x90;mm2_tp_define(key,C.players[1].chr+(tile-0x90)*16);tile=mm2_tp_id(key);
            }
            int p=BP_WIDE_PART(bp_rel_x(x)+(int)oam[i*4+3]-128,oam[i*4],tile,oam[i*4+2],-1,i);
            if(key>=0 && p>=0)mm2_tp_note(key,-1,p);
        }
        BP_SET_OBJECT(-1);
    }
    capture(&C.players[1]);restore_ram(saved,0);C.current=0;
    capture(&C.players[0]);mm2_coop_hud_capture();s_inside=0;
    mm2_slide_select_context();cyc_mod_set_regs(&original);
}
void mm2_coop_tick(void) {
    if(!s_on || !C.initialized)return;
    uint8_t saved[2048];memcpy(saved,mm2_bp_ram,sizeof saved);
    C.current=1;project(&C.players[1]);
    if(mm2_bp_player_feature(0))mm2_slide_frame_end();
    if(mm2_bp_player_feature(1))mm2_charge_frame_end();
    capture(&C.players[1]);restore_ram(saved,1);C.current=0;mm2_slide_select_context();
}
static void power(void *ctx) {(void)ctx;memset(&C,0,sizeof C);addresses();mm2_coop_view_reset();if(s_on&&s_view)cyc_video_request_width(s_view==1?640:320);}
static bool option(void *ctx,const char *name,const char *value) {
    (void)ctx;
    if(!strcmp(name,"--coop-p1")) {s_roster=!strcmp(value,"protoman");return true;}
    if(!strcmp(name,"--coop-view")) {
        s_view=!strcmp(value,"split")?1:!strcmp(value,"p1")?2:!strcmp(value,"p2")?3:0;
        if(s_view==1)cyc_video_request_width(640);return true;
    }
    if(strcmp(name,"--coop"))return false;
    s_on=strcmp(value,"off") && strcmp(value,"0");
    nes_mod_set_local_only("Two-player development",s_on);mm2_bp_refresh_hooks();mm2_ws_refresh();return true;
}
int mm2_coop_json(char *out,int cap) {
    int x=0,y=0,hp=0,status=0;
    for(int i=0;i<s_count;i++) {
        int a=s_addr[i],v=C.players[1].ram[i];
        if(a==A_obj_x)x|=v;if(a==A_obj_screen)x|=v<<8;
        if(a==A_obj_y)y=v;if(a==A_obj_hp)hp=v;if(a==Z_status)status=v;
    }
    int shots=0;for(int i=2;i<16;i++)shots+=(mm2_coop_read(1,(uint16_t)(A_obj_flag+i))&OBJ_EXISTS)!=0;
    return snprintf(out,cap,"\"coop\":{\"on\":%d,\"updates\":%llu,\"failures\":%llu,\"p2\":[%d,%d,%d,%d],\"charge\":%d,\"shots\":%d,\"weapon\":%d,\"palette\":[%d,%d,%d]}",s_on,(unsigned long long)C.updates,(unsigned long long)C.failures,x,y,hp,status,mm2_charge_counter_for(1),shots,mm2_coop_read(1,Z_weapon),mm2_coop_read(1,A_palette+0x11),mm2_coop_read(1,A_palette+0x12),mm2_coop_read(1,A_palette+0x13));
}
static int get(uint8_t *out,int cap) {if(cap<sizeof C)return -1;memcpy(C.magic,"CO03",4);C.pad=(uint8_t)s_on;C.roster=(uint8_t)s_roster;memcpy(out,&C,sizeof C);return sizeof C;}
static int valid(const uint8_t *in,int len) {return len==0?!s_on:in&&len==sizeof C&&!memcmp(in,"CO03",4)&&in[4]<=1&&in[6]==0&&in[7]==s_on&&in[8]==s_roster;}
static int set(const uint8_t *in,int len) {if(!valid(in,len))return 0;if(len)memcpy(&C,in,sizeof C);else memset(&C,0,sizeof C);return 1;}
void mm2_coop_register(void) {
    nes_mod_register_savestate_hook("mm2.coop",get,set);nes_mod_register_savestate_validator("mm2.coop",valid);
    mm2_coop_view_register();
}
const CycHostExtras *mm2_coop_extras(void) {
    static const CycHostOption opts[]={{"--coop",true,"on|off: simultaneous two-player development"},
        {"--coop-view",true,"shared|split|p1|p2: co-op display"},
        {"--coop-p1",true,"megaman|protoman: player one's character"}};
    static const CycHostExtras e={.power_on=power,.frame_begin=frame_begin,.input=input,.option=option,.options=opts,.option_count=3};return &e;
}
