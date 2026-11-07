/* Presentation consumes immutable per-seat snapshots; no simulation runs here. */
#include "mm2_coop.h"
#include "mm2_bp.h"
#include "mm2_proto.h"
#include "mm2_ws.h"
#include "cyc_render.h"
#include "cyc_video.h"
#include "mod_savestate.h"
#include <string.h>
#include <stdio.h>

static uint8_t s_meters[2][2][8*56],s_heads[2][24*16],s_boss[8*56];
static int s_hud_valid,s_boss_on;
int mm2_coop_view_json(char *out,int cap) {
    return snprintf(out,cap,"\"coop_view\":{\"hud_valid\":%d}",s_hud_valid);
}
static uint32_t s_panel[2][256*240];
static uint8_t s_opaque[CYC_VIDEO_MAX_WIDTH*240];
void mm2_coop_view_reset(void) {s_hud_valid=s_boss_on=0;}
typedef struct {
    char magic[4];uint8_t meters[2][2][8*56],heads[2][24*16],boss[8*56];
    uint8_t valid,boss_on;
} ViewSnapshot;
static int view_get(uint8_t *out,int cap) {
    if(cap<sizeof(ViewSnapshot))return -1;
    ViewSnapshot v={0};memcpy(v.magic,"CV01",4);
    memcpy(v.meters,s_meters,sizeof s_meters);memcpy(v.heads,s_heads,sizeof s_heads);memcpy(v.boss,s_boss,sizeof s_boss);
    v.valid=(uint8_t)s_hud_valid;v.boss_on=(uint8_t)s_boss_on;memcpy(out,&v,sizeof v);return sizeof v;
}
static int view_valid(const uint8_t *in,int len) {
    if(!len)return !mm2_coop_enabled();
    if(!in||len!=sizeof(ViewSnapshot)||memcmp(in,"CV01",4))return 0;
    ViewSnapshot v;memcpy(&v,in,sizeof v);return v.valid<=1&&v.boss_on<=1;
}
static int view_set(const uint8_t *in,int len) {
    if(!view_valid(in,len))return 0;
    if(!len){s_hud_valid=s_boss_on=0;return 1;}
    ViewSnapshot v;memcpy(&v,in,sizeof v);
    memcpy(s_meters,v.meters,sizeof s_meters);memcpy(s_heads,v.heads,sizeof s_heads);memcpy(s_boss,v.boss,sizeof s_boss);
    s_hud_valid=v.valid;s_boss_on=v.boss_on;return 1;
}
void mm2_coop_view_register(void) {
    nes_mod_register_savestate_hook("mm2.coop.view",view_get,view_set);
    nes_mod_register_savestate_validator("mm2.coop.view",view_valid);
}

static void decode_bar(uint8_t *out,const uint8_t *oam,int first) {
    memset(out,0,8*56);int min=255;
    for(int i=0;i<7;i++)if(oam[(first+i)*4]<min)min=oam[(first+i)*4];
    for(int i=0;i<7;i++) {
        const uint8_t *p=oam+(first+i)*4;
        for(int y=0;y<8;y++) {
            int dy=p[0]-min+y;if(dy<0||dy>=56)continue;
            int r=(p[2]&128)?7-y:y;
            uint8_t lo=mm2_tp_native_byte((uint16_t)(p[1]*16+r)),hi=mm2_tp_native_byte((uint16_t)(p[1]*16+r+8));
            for(int x=0;x<8;x++) {
                int b=(p[2]&64)?x:7-x,v=((lo>>b)&1)|(((hi>>b)&1)<<1);
                if(v)out[dy*8+x]=(uint8_t)((p[2]&3)*4+v);
            }
        }
    }
}
void mm2_coop_hud_capture(void) {
    if(!mm2_coop_enabled() || cyc_mod_isolated())return;
    CycModRegs original;cyc_mod_regs(&original);
    s_boss_on=RAM(Z_boss_ai)!=0 && RAM(A_obj_hp+1)!=0;
    for(int seat=0;seat<2;seat++) {
        if(!cyc_mod_isolate_begin())return;
        POKE(A_obj_hp,(uint8_t)mm2_coop_read(seat,A_obj_hp));
        int weapon=mm2_coop_read(seat,Z_weapon);POKE(Z_weapon,(uint8_t)weapon);
        for(int a=0x9C;a<=0xA6;a++)POKE((uint16_t)a,(uint8_t)mm2_coop_read(seat,(uint16_t)a));
        POKE(6,0);CycModRegs r=original;
        if(cyc_mod_call(0xCF5D,&r)) {
            int n=RAM(6)/4;uint8_t oam[256];memcpy(oam,mm2_bp_ram+A_oam,256);
            if(n>=7)decode_bar(s_meters[seat][0],oam,0);
            if(weapon && n>=14)decode_bar(s_meters[seat][1],oam,7);
            else memset(s_meters[seat][1],0,8*56);
            if(!seat && s_boss_on && n>=14)decode_bar(s_boss,oam,n-7);
        }
        if(!seat) {
            memset(s_heads[0],0,sizeof s_heads[0]);
            POKE(Z_sprite_slot,0);POKE(A_obj_ptr,0);POKE(A_anim_lo,0);POKE(A_anim_hi,0);
            int world=camera16()+128;
            POKE(A_obj_flag,0xC0);POKE(A_obj_screen,(uint8_t)(world>>8));
            POKE(A_obj_x,(uint8_t)world);POKE(A_obj_y,128);
            POKE(Z_invincible,0);POKE(Z_out_of_screen,0);POKE(6,0);r=original;
            if(cyc_mod_call(0xCD97,&r)) {
                int n=RAM(6)/4;
                for(int i=0;i<n;i++) {
                    const uint8_t *p=mm2_bp_ram+A_oam+i*4;
                    for(int y=0;y<8;y++)for(int x=0;x<8;x++) {
                        int dx=(int)p[3]+x-116,dy=(int)p[0]+1+y-112;
                        int row=(p[2]&128)?7-y:y,bit=(p[2]&64)?x:7-x;
                        int v=(mm2_tp_native_byte((uint16_t)(p[1]*16+row))>>bit)&1;
                        v|=((mm2_tp_native_byte((uint16_t)(p[1]*16+row+8))>>bit)&1)<<1;
                        if(dx>=0&&dx<24&&dy>=0&&dy<16&&v)s_heads[0][dy*24+dx]=(uint8_t)((p[2]&3)*4+v);
                    }
                }
            }
        }
        cyc_mod_isolate_end();
    }
    if(mm2_coop_character(0)) {memcpy(s_heads[1],s_heads[0],sizeof s_heads[0]);mm2_proto_head(s_heads[0]);}
    else mm2_proto_head(s_heads[1]);
    s_hud_valid=1;
    cyc_mod_set_regs(&original);
}
static void pixel(uint32_t *out,int W,int H,int x,int y,uint32_t color) {
    if(x>=0&&x<W&&y>=0&&y<H)out[y*W+x]=color;
}
static void glyph(uint32_t *out,int W,int H,int x,int y,char c,uint32_t color) {
    static const char chars[]="P12H A W B Q F M C3";
    static const uint16_t bits[]={0x7BE4,0x2C97,0x73E7,0x5BED,0,0x7BED,0,0x5BFD,0,0x6BAE,0,0x7BE3,0,0x79A4,0,0x5FED,0,0x7927,0x73CF};
    const char *p=strchr(chars,c);if(!p)return;unsigned mask=bits[p-chars];
    for(int r=0;r<5;r++)for(int col=0;col<3;col++)if(mask&(1u<<(14-r*3-col)))pixel(out,W,H,x+col,y+r,color);
}
void mm2_coop_hud(uint32_t *out,int W,int H,int own) {
    if(!mm2_coop_enabled() || !s_hud_valid)return;
    static const char weapons[]="PHAWBQFMC123";
    for(int seat=0;seat<2;seat++) {
        if(own>=0&&seat!=own)continue;
        int top=8+(own<0?seat*88:0);
        uint32_t accent=seat?0xFFFF5050:0xFF50A8FF;
        /* Keep native white meter tiles and the portrait distinct from terrain. */
        for(int y=0;y<86;y++)for(int x=0;x<32;x++)pixel(out,W,H,4+x,top+y,0xFF000000);
        glyph(out,W,H,9,top+2,'P',accent);glyph(out,W,H,15,top+2,seat?'2':'1',0xFFFFFFFF);
        for(int meter=0;meter<2;meter++)for(int y=0;y<56;y++)for(int x=0;x<8;x++) {
            int v=s_meters[seat][meter][y*8+x];
            if(v)pixel(out,W,H,8+meter*16+x,top+12+y,mm2_coop_color(seat,v/4,v&3,0));
        }
        int weapon=mm2_coop_read(seat,Z_weapon);
        glyph(out,W,H,26,top+70,weapons[weapon<12?weapon:0],0xFFFFFFFF);
        for(int y=0;y<16;y++)for(int x=0;x<24;x++) {
            int v=s_heads[seat][y*24+x];
            if(v)pixel(out,W,H,4+x,top+70+y,mm2_coop_color(seat,v/4,v&3,mm2_coop_character(seat)?8:0));
        }
    }
    if(s_boss_on)for(int y=0;y<56;y++)for(int x=0;x<8;x++) {
        int v=s_boss[y*8+x];if(v)pixel(out,W,H,W-16+x,20+y,cyc_render_color(16+v));
    }
}
static void scene(uint32_t *out,int seat,int W) {
    const Mm2Frame *f=&g_mm2_frame;
    int body=seat<0?0:(mm2_coop_read(seat,A_obj_screen)<<8)|mm2_coop_read(seat,A_obj_x);
    int cam=seat<0?f->cam-(W-256)/2:body-128;
    if(seat>=0) {
        int left=f->run_start*256,right=(f->run_end+1)*256-256;
        if(cam<left)cam=left;if(cam>right)cam=right;
    }
    for(int y=0;y<240;y++)for(int x=0;x<W;x++) {
        uint8_t tile=0,pal=0;int wx=cam+x;
        int ok=mm2_world_shadow_tile(f->stage,wx,y,&tile,&pal),v=0;
        if(ok) {
            uint16_t a=(uint16_t)(cyc_render_line_bg_table(y)+tile*16+(y&7));int bit=7-(wx&7);
            v=((cyc_render_chr(a)>>bit)&1)|(((cyc_render_chr(a+8)>>bit)&1)<<1);
        }
        out[y*W+x]=cyc_render_color(pal*4+v);s_opaque[y*W+x]=(uint8_t)(v!=0);
    }
    for(int i=f->count-1;i>=0;i--) {
        const Mm2Part *p=&f->parts[i];if(p->flags&MM2_PART_HUD)continue;
        int sx=p->rel+f->cam-cam;
        for(int y=0;y<8;y++)for(int x=0;x<8;x++) {
            int px=sx+x,py=p->y+1+y;if(px<0||px>=W||py<0||py>=240)continue;
            if((p->attr&32)&&s_opaque[py*W+px])continue;
            int row=(p->attr&128)?7-y:y,bit=(p->attr&64)?x:7-x;
            uint16_t a=(uint16_t)(cyc_render_line_sprite_table(py)+p->tile*16+row);
            int v=((cyc_render_chr(a)>>bit)&1)|(((cyc_render_chr(a+8)>>bit)&1)<<1);
            if(v)out[py*W+px]=mm2_coop_color((p->flags&32)!=0,p->attr&3,v,p->flags);
        }
    }
    mm2_coop_hud(out,W,240,seat);
}
int mm2_coop_shared_fallback(uint32_t *out,int W,int H) {
    if(!mm2_coop_enabled() || mm2_coop_view_mode() || H!=240 || W<256 || W>CYC_VIDEO_MAX_WIDTH ||
       !g_mm2_frame.valid || g_mm2_frame.stage_on!=MM2_SCENE_STAGE || !mm2_world_ready())return 0;
    /* A paused state has no freshly rasterized background. Its immutable
     * world/sprite snapshots still provide both players and their own HUDs. */
    scene(out,-1,W);return 1;
}
int mm2_coop_view(uint32_t *out,int W,int H) {
    int mode=mm2_coop_view_mode();
    if(!mm2_coop_enabled()||!mode||H!=240||!g_mm2_frame.valid||g_mm2_frame.stage_on!=MM2_SCENE_STAGE)return 0;
    if(mode==1) {
        scene(s_panel[0],0,256);scene(s_panel[1],1,256);
        int half=W/2;
        for(int y=0;y<H;y++)for(int x=0;x<W;x++) {
            int seat=x>=half,local=x-(seat?half:0),span=seat?W-half:half;
            out[y*W+x]=s_panel[seat][y*256+local*256/span];
        }
        for(int y=0;y<H;y++)out[y*W+half]=0xFF000000;
    } else {
        int seat=mode==3;scene(s_panel[seat],seat,256);
        for(int y=0;y<H;y++)for(int x=0;x<W;x++)out[y*W+x]=s_panel[seat][y*256+x*256/W];
    }
    return 1;
}
