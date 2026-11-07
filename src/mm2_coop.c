/* Simultaneous players share one native world; only player-owned RAM is projected. */
#include "mm2_coop.h"
#include "mm2_bp.h"
#include "mm2_proto.h"
#include "mm2_ws.h"
#include "mm2_weapons.h"
#include "cyc_host_extras.h"
#include "logical_input.h"
#include "mod_runtime.h"
#include "mod_savestate.h"
#include "mod_function_hooks.h"
#include "cyc_render.h"
#include "cyc_video.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_PERSONAL = 768, NATIVE_DEATH = 0xC10B, NATIVE_EXPLOSION = 0xC393, CHECKPOINT_MAPSETS = 0xBB06 };
typedef struct {
    uint8_t ram[MAX_PERSONAL], held, previous;
    uint8_t chr[256];
    uint8_t dead, blast, ticks, cause;
} Player;
typedef struct {
    char magic[4];
    uint8_t initialized, stage, current, pad;
    uint8_t roster, anchor, wiping, restarting, checkpoint, revive_pending, reserved[2];
    Player players[2];
    uint64_t updates, failures;
    uint64_t deaths[2], revivals[2], handoffs, wipes;
} Coop;
static Coop C;
static int s_on, s_inside, s_player_call;
static int s_view;
static int s_roster;
static uint16_t s_addr[MAX_PERSONAL];
static int s_count;
static uint16_t s_index[2048];
static int s_drawn;
typedef struct {const char *id;int enabled;} HookSetting;
static HookSetting *s_hook_settings;
static int s_hook_capacity;
uint8_t mm2_world_prg_byte(int bank, unsigned short addr);
bool mm2_world_init(void);
bool mm2_world_ready(void);
void mm2_ws_precompose(void);

int mm2_coop_enabled(void) { return s_on; }
int mm2_coop_seat(void) { return s_on ? C.current : 0; }
int mm2_coop_character(int seat) { return s_roster ^ (seat&1); }
int mm2_coop_camera_seat(int seat) {
    return C.initialized && C.players[seat].dead && !C.players[seat^1].dead?(seat^1):seat;
}
static int personal(const Player *p,int addr) {return p->ram[s_index[addr]-1];}
static void personal_set(Player *p,int addr,int value) {p->ram[s_index[addr]-1]=(uint8_t)value;}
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
    if(!s_on || addr<0x900 || addr>=0xA00)return 0;
    C.players[C.current].chr[addr-0x900]=value;
    return C.current!=C.anchor;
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
static void capture_chr(Player *p) {
    for(int i=0;i<256;i++)p->chr[i]=mm2_tp_native_byte((uint16_t)(0x900+i));
}
static void clear_combat(int seat) {
    mm2_slide_reset_seat(seat);mm2_charge_reset_seat(seat);
    for(int slot=2;slot<16;slot++)POKE((uint16_t)(A_obj_flag+slot),0);
    for(int a=0x5A0;a<0x5A6;a++)POKE((uint16_t)a,0);
    POKE(Z_hit_type,0);POKE(Z_timer,0);POKE(0xAB,0);POKE(0xAC,0);
}
static void begin_wipe(void) {
    if(C.wiping)return;
    C.wiping=1;C.revive_pending=0;C.wipes++;
    C.players[0].blast=C.players[1].blast=0;
}
static int death_hook(uint16_t addr) {
    (void)addr;
    if(!s_on || !C.initialized || C.restarting || (cyc_mod_isolated()&&!s_player_call))return 0;
    if(C.wiping && !cyc_mod_isolated())return 0;
    Player *p=&C.players[C.current];
    int fresh=!p->dead;
    if(fresh) {
        p->cause=RAM(Z_status);p->dead=1;p->blast=p->cause==0;p->ticks=0;
        C.deaths[C.current]++;
        clear_combat(C.current);
        mm2_audio_reset(); /* The death cue takes priority on the common APU. */
    }
    POKE(A_obj_hp,0);
    if(C.players[0].dead && C.players[1].dead && !cyc_mod_isolated()) {
        begin_wipe();capture(p);
        return 0; /* Only a team wipe enters the native blocking restart. */
    }
    if(fresh && !(C.players[0].dead && C.players[1].dead)) {
        int q=RAM(0x66);
        if(q<16) {POKE((uint16_t)(0x580+q),cyc_mod_peek(NATIVE_DEATH+1));POKE(0x66,(uint8_t)(q+1));}
    }
    POKE(Z_status,0);POKE(A_obj_flag,0);POKE(Z_invincible,255);POKE(Z_scroll_dir,0);
    capture(p);
    return 1; /* Return to the native caller; the common world keeps running. */
}
static int restart_hook(uint16_t addr) {
    (void)addr;
    if(s_on && C.initialized && C.wiping && !cyc_mod_isolated()) {
        C.initialized=0;C.restarting=1;C.anchor=C.current=0;
        mm2_slide_select_context();mm2_coop_view_reset();
    }
    return 0;
}
static int checkpoint_at(int world) {
    int result=0,screen=world>>8,bank=RAM(Z_stage)&7;
    for(int i=1;i<6;i++) {
        int threshold=mm2_world_prg_byte(bank,(uint16_t)(CHECKPOINT_MAPSETS+i));
        if(screen<threshold)break;
        result=i;
    }
    return result;
}
static int clear_tile(int c) {return c==0 || c==2 || c==4;}
static int floor_tile(int c) {return c==1 || (c>=5&&c<=7);}
static int safe_position(int *x,int *y) {
    static const int offset[]={24,-24,0,8,-8,16,-16,32,-32};
    int status=RAM(Z_status),base=(RAM(A_obj_screen)<<8)|RAM(A_obj_x),yy=RAM(A_obj_y);
    if(status<3 || status>8 || status==6 || yy<16 || yy>222 || RAM(Z_scroll_dir) || RAM(Z_out_of_screen))return 0;
    if(!cyc_mod_isolate_begin())return 0;
    int found=0;
    for(int i=0;i<sizeof offset/sizeof offset[0];i++) {
        int xx=base+offset[i];
        if(xx<RAM(0x14)*256+8 || xx>(RAM(0x15)+1)*256-9)continue;
        if(clear_tile(mm2_bp_probe_class(xx-8,yy-12)) && clear_tile(mm2_bp_probe_class(xx+8,yy-12)) &&
           clear_tile(mm2_bp_probe_class(xx,yy)) && floor_tile(mm2_bp_probe_class(xx-6,yy+12)) &&
           floor_tile(mm2_bp_probe_class(xx+6,yy+12))) {*x=xx;*y=yy;found=1;break;}
    }
    cyc_mod_isolate_end();return found;
}
static void initialize_players(void) {
    Player old[2],base={0};memcpy(old,C.players,sizeof old);
    int retain=C.restarting && C.stage==RAM(Z_stage),x=0,y=0;
    capture(&base);capture_chr(&base);C.anchor=C.current=0;
    int safe=safe_position(&x,&y);
    for(int seat=0;seat<2;seat++) {
        C.current=(uint8_t)seat;project(&base);
        clear_combat(seat);
        if(seat && safe) {POKE(A_obj_screen,(uint8_t)(x>>8));POKE(A_obj_x,(uint8_t)x);POKE(A_obj_y,(uint8_t)y);}
        if(retain) {
            POKE(Z_weapon,(uint8_t)personal(&old[seat],Z_weapon));
            for(int a=0x9C;a<=0xA6;a++)POKE((uint16_t)a,(uint8_t)personal(&old[seat],a));
        }
        POKE(A_obj_hp,28);POKE(Z_invincible,0);
        mm2_weapons_refresh_graphics();
        Player *p=&C.players[seat];p->dead=p->blast=p->ticks=p->cause=0;
        p->held=old[seat].held;p->previous=p->held;
        capture(p);if(!seat)capture_chr(p);
    }
    C.current=0;project(&C.players[0]);mm2_slide_select_context();
    C.initialized=1;C.stage=RAM(Z_stage);C.checkpoint=RAM(0xB0);
    C.wiping=C.restarting=C.revive_pending=0;mm2_coop_view_reset();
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
static int private_pit(void) {
    if(RAM(Z_scroll_dir)!=3)return 0;
    if(RAM(Z_scroll_x))return 1;
    int cam=RAM(Z_screen_id),index=RAM(0x38),bank=RAM(Z_stage)&7;
    /* The same boundary tests as _check_scroll. A legitimate downward room
     * exit must not be mistaken for a pit while its scene handoff is pending. */
    if(cam && cam==RAM(0x14) && index &&
       (mm2_world_prg_byte(bank,(uint16_t)(0xB400+index-1))&0x80))return 0;
    if(cam==RAM(0x15) && (mm2_world_prg_byte(bank,(uint16_t)(0xB400+index))&0x40))return 0;
    return 1;
}
static int controller_hooks(int enable) {
    int count=nes_mod_function_hook_count();
    if(enable) {
        if(count>s_hook_capacity) {
            HookSetting *next=(HookSetting *)realloc(s_hook_settings,(size_t)count*sizeof *next);
            if(!next)return 0;
            s_hook_settings=next;s_hook_capacity=count;
        }
        /* Isolated calls normally suppress all hooks. Permit only the death
         * boundary here; controller/graphics hooks already ran explicitly,
         * and speculative world callbacks must not mutate shared host state. */
        for(int i=0;i<count;i++) {
            HookSetting *s=&s_hook_settings[i];
            nes_mod_function_hook_at(i,&s->id,NULL,&s->enabled,NULL);
            if(s->enabled && strcmp(s->id,"mm2.coop.death"))nes_mod_set_function_hook_enabled(s->id,0);
        }
        cyc_mod_allow_isolated_hooks(true);
    } else {
        cyc_mod_allow_isolated_hooks(false);
        for(int i=0;i<count;i++) {
            HookSetting *s=&s_hook_settings[i];
            if(s->enabled && strcmp(s->id,"mm2.coop.death"))nes_mod_set_function_hook_enabled(s->id,1);
        }
    }
    return 1;
}
static int player_call(uint16_t routine,CycModRegs *regs,int projectile_view) {
    if(!cyc_mod_isolate_begin())return 0;
    if(projectile_view) {
        int x=(RAM(A_obj_screen)<<8)|RAM(A_obj_x),cam=x-128;
        int left=RAM(0x14)*256,right=(RAM(0x15)+1)*256-256;
        if(cam<left)cam=left;if(cam>right)cam=right;
        POKE(Z_screen_id,(uint8_t)(cam>>8));POKE(Z_scroll_x,(uint8_t)cam);
    }
    int hooked=routine==0x84F9;
    if(hooked && !controller_hooks(1)) {cyc_mod_isolate_end();return 0;}
    int previous_call=s_player_call;s_player_call=1;
    int ok=cyc_mod_call(routine,regs);
    if(ok && routine==0x84F9 && C.players[C.current].dead) {
        POKE(Z_status,0);POKE(A_obj_hp,0);POKE(A_obj_flag,0);POKE(Z_invincible,255);
    }
    if(ok && routine==0x84F9 && private_pit()) {
        POKE(Z_status,1);death_hook(NATIVE_DEATH);
    }
    s_player_call=previous_call;
    if(hooked)controller_hooks(0);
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
    if(C.wiping && !C.restarting)return 0;
    int minimum=C.initialized?2:3;
    if((!C.initialized || !C.players[C.anchor].dead) &&
       (RAM(Z_status)<minimum || RAM(Z_status)>10 || RAM(Z_time_stopper) || RAM(Z_scroll_dir)))return 0;
    if (!C.initialized || C.stage!=RAM(Z_stage)) {
        initialize_players();
    }
    int other=C.anchor^1;Player *p=&C.players[other];
    uint8_t saved[2048];memcpy(saved,mm2_bp_ram,sizeof saved);
    CycModRegs regs,original;cyc_mod_regs(&original);regs=original;
    s_inside=1;C.current=(uint8_t)other;
    project(p);controls(p);
    mm2_slide_select_context();
    int ok=1;
    if(!p->dead) {
    mm2_weapons_dispatch();
    if(mm2_bp_player_feature(1))mm2_charge_dispatch();
    int handled=mm2_bp_player_feature(0)?mm2_slide_dispatch():0;
    unsigned bullets=0;for(int s=2;s<=4;s++)if(RAM((uint16_t)(A_obj_flag+s))&OBJ_EXISTS)bullets|=1u<<s;
    if(mm2_proto_enabled() && !RAM(Z_weapon) && !mm2_proto_shot_available())
        POKE(Z_joy_new,(uint8_t)(RAM(Z_joy_new)&~BTN_B));
    ok=handled || player_call(0x84F9,&regs,0);
    if(mm2_proto_enabled() && !RAM(Z_weapon))for(int s=2;s<=4;s++)
        if(!(bullets&(1u<<s)) && (RAM((uint16_t)(A_obj_flag+s))&OBJ_EXISTS) && !mm2_charge_kind(s))
            POKE((uint16_t)(A_obj_y+s),(uint8_t)(RAM((uint16_t)(A_obj_y+s))+3));
    if(mm2_bp_player_feature(0))mm2_slide_after_run();
    if(mm2_bp_player_feature(1))mm2_charge_after_run();
    }
    /* Run only the personal projectile pool, not enemies or the frame loop. */
    if(ok && (!p->dead || p->ticks) && (mm2_world_ready() || mm2_world_init())) {
        uint16_t trajectory=(uint16_t)(mm2_world_prg_byte(14,0x8188)|(mm2_world_prg_byte(14,0x8189)<<8));
        ok=player_call(trajectory,&regs,1);
    }
    if (ok) {capture(p);C.updates++;} else C.failures++;
    restore_ram(saved,1);C.current=C.anchor;s_inside=0;
    mm2_slide_select_context();cyc_mod_set_regs(&original);
    if(C.players[0].dead && C.players[1].dead) {
        begin_wipe();POKE(A_obj_hp,0);POKE(Z_status,C.players[C.anchor].cause);
        original.pc=NATIVE_DEATH;cyc_mod_set_regs(&original);
        return 2; /* Transfer into the native routine, without an isolated call. */
    }
    return C.players[C.anchor].dead?1:0;
}
static void input(void *ctx,uint8_t b[2]) {
    (void)ctx;
    for(int i=0;i<2;i++)C.players[i].held=reverse(nes_input_seat(i+1));
    if(s_on) {
        C.current=(uint8_t)(C.anchor^1);const CycHostExtras *w=mm2_weapons_extras();w->input(w->ctx,b);C.current=C.anchor;
        b[0]=C.wiping?(uint8_t)(nes_input_seat(1)|nes_input_seat(2)):nes_input_seat(C.anchor+1);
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
    if(!C.players[C.anchor].dead || C.wiping)capture(&C.players[C.anchor]);
    capture_chr(&C.players[C.anchor]);
    for(int seat=0;seat<2;seat++) {
    Player *p=&C.players[seat];C.current=(uint8_t)seat;
    if(p->blast && !C.wiping) {
        project(p);CycModRegs r=original;
        if(player_call(NATIVE_EXPLOSION,&r,0)) {p->blast=0;p->ticks=160;capture(p);}
        else {p->blast=0;C.failures++;}
    }
    if((seat==C.anchor && (!p->dead || C.wiping)) || (p->dead && !p->ticks))continue;
    project(p);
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
        if(ok){n=RAM(0x06)/4;memcpy(oam,mm2_bp_ram+A_oam,sizeof oam);capture(p);}
        cyc_mod_isolate_end();project(p);
        if(!ok){C.failures++;continue;}
        int x=(RAM((uint16_t)(A_obj_screen+obj))<<8)|RAM((uint16_t)(A_obj_x+obj));
        if(obj==0 && mm2_proto_extra(0,bp_rel_x(x)))continue;
        if(obj && mm2_charge_kind(obj) && mm2_charge_extra(obj,bp_rel_x(x)))continue;
        BP_SET_OBJECT(obj);
        for(int i=0;i<n;i++) {
            int tile=oam[i*4+1],key=-1;
            if(tile>=0x90 && tile<0xA0) {
                key=1088+seat*16+tile-0x90;mm2_tp_define(key,p->chr+(tile-0x90)*16);tile=mm2_tp_id(key);
            }
            int p=BP_WIDE_PART(bp_rel_x(x)+(int)oam[i*4+3]-128,oam[i*4],tile,oam[i*4+2],-1,i);
            if(key>=0 && p>=0)mm2_tp_note(key,-1,p);
        }
        BP_SET_OBJECT(-1);
    }
    capture(p);
    }
    restore_ram(saved,0);C.current=C.anchor;
    if(!C.players[C.anchor].dead || C.wiping)capture(&C.players[C.anchor]);
    mm2_coop_hud_capture();s_inside=0;
    mm2_slide_select_context();cyc_mod_set_regs(&original);
}
static void change_anchor(int next) {
    /* Preserve this frame before selecting the next actor's mutable CHR. */
    mm2_ws_precompose();
    C.anchor=C.current=(uint8_t)next;project(&C.players[next]);
    for(int i=0;i<256;i++)mm2_tp_native_poke((uint16_t)(0x900+i),C.players[next].chr[i]);
    mm2_slide_select_context();C.handoffs++;
}
static void revive_player(int seat,int x,int y) {
    uint8_t saved[2048];memcpy(saved,mm2_bp_ram,sizeof saved);
    Player old=C.players[seat];
    C.current=(uint8_t)seat;
    clear_combat(seat);
    POKE(A_obj_ptr,0);POKE(A_obj_flag,(uint8_t)(OBJ_EXISTS|(RAM(A_obj_flag)&OBJ_FACING_RIGHT)));
    POKE(A_obj_screen,(uint8_t)(x>>8));POKE(A_obj_x,(uint8_t)x);POKE(A_obj_y,(uint8_t)y);
    POKE(A_obj_xfrac,0);POKE(A_obj_yfrac,0);POKE(A_anim_lo,0);POKE(A_anim_hi,0);
    POKE(A_xspd,0);POKE(A_xspd_frac,0);POKE(A_yspd,0);POKE(A_yspd_frac,0);
    POKE(Z_status,3);POKE(Z_ladder,0);POKE(Z_out_of_screen,0);POKE(Z_invincible,60);POKE(A_obj_hp,28);
    POKE(Z_weapon,(uint8_t)personal(&old,Z_weapon));
    for(int a=0x9C;a<=0xA6;a++)POKE((uint16_t)a,(uint8_t)personal(&old,a));
    mm2_weapons_refresh_graphics();
    Player *p=&C.players[seat];p->dead=p->blast=p->ticks=p->cause=0;p->previous=p->held;
    capture(p);restore_ram(saved,0);C.current=C.anchor;mm2_slide_select_context();
    C.revivals[seat]++;C.revive_pending&=(uint8_t)~(1u<<seat);
}
void mm2_coop_tick(void) {
    if(!s_on || !C.initialized)return;
    for(int seat=0;seat<2;seat++)if(C.players[seat].ticks && !--C.players[seat].ticks)
        for(int slot=2;slot<16;slot++)personal_set(&C.players[seat],A_obj_flag+slot,0);
    if(C.wiping)return;
    uint8_t saved[2048];memcpy(saved,mm2_bp_ram,sizeof saved);
    int other=C.anchor^1;
    C.current=(uint8_t)other;project(&C.players[other]);
    if(mm2_bp_player_feature(0))mm2_slide_frame_end();
    if(mm2_bp_player_feature(1))mm2_charge_frame_end();
    capture(&C.players[other]);restore_ram(saved,1);C.current=C.anchor;mm2_slide_select_context();
    if(!mm2_bp_pass_done() || mm2_scene_get()!=MM2_SCENE_STAGE)return;
    if(C.players[C.anchor].dead && !C.players[other].dead)change_anchor(other);
    if(!C.players[C.anchor].dead)capture(&C.players[C.anchor]);
    if(RAM(Z_scroll_dir) || RAM(Z_time_stopper))return;
    int checkpoint=C.checkpoint;
    for(int seat=0;seat<2;seat++)if(!C.players[seat].dead) {
        int pos=(personal(&C.players[seat],A_obj_screen)<<8)|personal(&C.players[seat],A_obj_x);
        int reached=checkpoint_at(pos);if(reached>checkpoint)checkpoint=reached;
    }
    if(checkpoint>C.checkpoint) {
        C.checkpoint=(uint8_t)checkpoint;
        for(int seat=0;seat<2;seat++)if(C.players[seat].dead)C.revive_pending|=(uint8_t)(1u<<seat);
    }
    int x=0,y=0;
    if(C.revive_pending && safe_position(&x,&y))
        for(int seat=0;seat<2;seat++)if((C.revive_pending&(1u<<seat)) && C.players[seat].dead)revive_player(seat,x,y);
}
static void state_loaded(void *ctx) {
    (void)ctx;
    /* A paused load presents before frame_begin; restore the seat layout now. */
    if(s_on&&s_view)cyc_video_request_width(s_view==1?640:320);
}
static void power(void *ctx) {(void)ctx;memset(&C,0,sizeof C);addresses();mm2_coop_view_reset();state_loaded(NULL);}
static bool option(void *ctx,const char *name,const char *value) {
    (void)ctx;
    if(!strcmp(name,"--coop-p1")) {s_roster=!strcmp(value,"protoman");return true;}
    if(!strcmp(name,"--coop-view")) {
        s_view=!strcmp(value,"split")?1:!strcmp(value,"p1")?2:!strcmp(value,"p2")?3:0;
        if(s_view)cyc_video_request_width(s_view==1?640:320);return true;
    }
    if(strcmp(name,"--coop"))return false;
    s_on=strcmp(value,"off") && strcmp(value,"0");
    nes_mod_set_local_only("Two-player development",s_on);
    nes_mod_set_function_hook_enabled("mm2.coop.death",s_on);
    nes_mod_set_function_hook_enabled("mm2.coop.restart",s_on);
    mm2_bp_refresh_hooks();mm2_ws_refresh();return true;
}
int mm2_coop_json(char *out,int cap) {
    int x=0,y=0,hp=0,status=0;
    for(int i=0;i<s_count;i++) {
        int a=s_addr[i],v=C.players[1].ram[i];
        if(a==A_obj_x)x|=v;if(a==A_obj_screen)x|=v<<8;
        if(a==A_obj_y)y=v;if(a==A_obj_hp)hp=v;if(a==Z_status)status=v;
    }
    int shots=0;for(int i=2;i<16;i++)shots+=(mm2_coop_read(1,(uint16_t)(A_obj_flag+i))&OBJ_EXISTS)!=0;
    int w0=mm2_coop_read(0,Z_weapon),w1=mm2_coop_read(1,Z_weapon);
    int e0=w0>0&&w0<12?mm2_coop_read(0,(uint16_t)(0x9B+w0)):0;
    int e1=w1>0&&w1<12?mm2_coop_read(1,(uint16_t)(0x9B+w1)):0;
    return snprintf(out,cap,"\"coop\":{\"on\":%d,\"updates\":%llu,\"failures\":%llu,\"p2\":[%d,%d,%d,%d],\"charge\":%d,\"shots\":%d,\"weapon\":%d,\"palette\":[%d,%d,%d],\"anchor\":%d,\"alive\":[%d,%d],\"hp\":[%d,%d],\"weapons\":[%d,%d],\"ammo\":[%d,%d],\"held\":[%d,%d],\"charges\":[%d,%d],\"checkpoint\":%d,\"wiping\":%d,\"deaths\":[%llu,%llu],\"revivals\":[%llu,%llu],\"handoffs\":%llu,\"wipes\":%llu}",
        s_on,(unsigned long long)C.updates,(unsigned long long)C.failures,x,y,hp,status,mm2_charge_counter_for(1),shots,
        w1,mm2_coop_read(1,A_palette+0x11),mm2_coop_read(1,A_palette+0x12),mm2_coop_read(1,A_palette+0x13),
        C.anchor,C.initialized&&!C.players[0].dead,C.initialized&&!C.players[1].dead,
        mm2_coop_read(0,A_obj_hp),mm2_coop_read(1,A_obj_hp),w0,w1,e0,e1,C.players[0].held,C.players[1].held,
        mm2_charge_counter_for(0),mm2_charge_counter_for(1),C.checkpoint,C.wiping,
        (unsigned long long)C.deaths[0],(unsigned long long)C.deaths[1],(unsigned long long)C.revivals[0],(unsigned long long)C.revivals[1],
        (unsigned long long)C.handoffs,(unsigned long long)C.wipes);
}
static int get(uint8_t *out,int cap) {if(cap<sizeof C)return -1;memcpy(C.magic,"CO04",4);C.pad=(uint8_t)s_on;C.roster=(uint8_t)s_roster;memcpy(out,&C,sizeof C);return sizeof C;}
static int valid(const uint8_t *in,int len) {
    if(!len)return !s_on;
    if(!in || len!=sizeof C)return 0;
    Coop next;memcpy(&next,in,sizeof next);
    if(memcmp(next.magic,"CO04",4)||next.initialized>1||next.anchor>1||next.current!=next.anchor||next.pad!=s_on||next.roster!=s_roster||
       next.wiping>1||next.restarting>1||next.checkpoint>5||next.revive_pending>3)return 0;
    for(int i=0;i<2;i++)if(next.players[i].dead>1 || next.players[i].blast>1 || next.players[i].ticks>160)return 0;
    return 1;
}
static int set(const uint8_t *in,int len) {if(!valid(in,len))return 0;if(len)memcpy(&C,in,sizeof C);else memset(&C,0,sizeof C);mm2_slide_select_context();return 1;}
void mm2_coop_register(void) {
    if(!nes_mod_register_function_entry_plugin("mm2.coop.death",NATIVE_DEATH,death_hook) ||
       !nes_mod_register_function_entry_plugin("mm2.coop.restart",0x80AB,restart_hook)) {
        fputs("Co-op hook registration failed\n",stderr);exit(1);
    }
    nes_mod_set_function_hook_enabled("mm2.coop.death",s_on);
    nes_mod_set_function_hook_enabled("mm2.coop.restart",s_on);
    nes_mod_register_savestate_hook("mm2.coop",get,set);nes_mod_register_savestate_validator("mm2.coop",valid);
    mm2_coop_view_register();
}
const CycHostExtras *mm2_coop_extras(void) {
    static const CycHostOption opts[]={{"--coop",true,"on|off: simultaneous two-player development"},
        {"--coop-view",true,"shared|split|p1|p2: co-op display"},
        {"--coop-p1",true,"megaman|protoman: player one's character"}};
    static const CycHostExtras e={.power_on=power,.frame_begin=frame_begin,.state_loaded=state_loaded,.input=input,.option=option,.options=opts,.option_count=3};return &e;
}
