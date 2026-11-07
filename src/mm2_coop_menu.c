/* A common native NMI wait freezes the world; inventory belongs to each seat. */
#include "mm2_coop_menu.h"
#include "mm2_coop.h"
#include "mm2_bp.h"
#include "mm2_weapons.h"
#include "mm2_ws.h"
#include "cyc_host_extras.h"
#include "logical_input.h"
#include "mod_runtime.h"
#include "mod_function_hooks.h"
#include "mod_savestate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MENU_ENTRY=0xC573, NMI_WAIT=0xC07F, TANK=12 };
typedef struct {
    char magic[4];
    uint8_t on, active, owner, pending;
    uint8_t cursor[2], held[2], previous[2], repeat[2];
    uint64_t opens[2], selections[2], tanks[2];
} Menu;
static Menu M;
static uint8_t reverse(uint8_t x) {
    x=(uint8_t)((x>>4)|(x<<4));x=(uint8_t)(((x&0xCC)>>2)|((x&0x33)<<2));
    return (uint8_t)(((x&0xAA)>>1)|((x&0x55)<<1));
}
int mm2_coop_menu_active(void) {return mm2_coop_enabled() && M.active;}
static int acquired(int id) {
    return id==0 || id==TANK || (RAM(id<=8?0x9A:0x9B)&(1u<<(id<=8?id-1:id-9)));
}
static void move(int seat,int direction) {
    int next=M.cursor[seat];
    do {next=(next+direction+13)%13;}while(!acquired(next));
    M.cursor[seat]=(uint8_t)next;
}
static void sound(int id) {
    int q=RAM(0x66);if(q<16){POKE((uint16_t)(0x580+q),(uint8_t)id);POKE(0x66,(uint8_t)(q+1));}
}
static int menu_hook(uint16_t addr) {
    if(!mm2_coop_enabled() || cyc_mod_isolated())return 0;
    if(!M.active) {
        int owner=M.pending?M.pending-1:mm2_coop_seat();M.pending=0;
        if(!mm2_coop_menu_ready(owner))return 1;
        M.active=1;M.owner=(uint8_t)owner;M.opens[owner]++;
        for(int seat=0;seat<2;seat++) {
            M.cursor[seat]=(uint8_t)mm2_coop_read(seat,Z_weapon);
            M.previous[seat]=M.held[seat];M.repeat[seat]=0;
            mm2_weapons_clear_pending(seat);
        }
        sound(0x32);
    } else {
        int resume=(M.held[M.owner]&~M.previous[M.owner]&BTN_START)!=0,changed=0;
        for(int seat=0;seat<2;seat++) {
            uint8_t held=M.held[seat],fresh=(uint8_t)(held&~M.previous[seat]);
            int allowed=(mm2_coop_view_mode()!=0 || seat==M.owner) && mm2_coop_menu_ready(seat);
            if(allowed && !resume) {
                int direction=(held&BTN_UP)?-1:(held&BTN_DOWN)?1:0;
                if((held&(BTN_UP|BTN_DOWN))==(BTN_UP|BTN_DOWN))direction=0;
                if(!direction)M.repeat[seat]=0;
                else if((fresh&(BTN_UP|BTN_DOWN)) || !M.repeat[seat]) {
                    move(seat,direction);M.repeat[seat]=(fresh&(BTN_UP|BTN_DOWN))?24:8;sound(0x2F);
                } else M.repeat[seat]--;
                if(fresh&BTN_A) {
                    if(M.cursor[seat]==TANK) {
                        if(mm2_coop_menu_tank(seat)){M.tanks[seat]++;changed=1;sound(0x28);}
                    } else if(mm2_coop_menu_select(seat,M.cursor[seat])) {
                        M.selections[seat]++;changed=1;sound(0x2F);
                    }
                }
            }
            M.previous[seat]=held;
        }
        if(changed)mm2_coop_hud_capture();
        if(resume) {
            M.active=0;mm2_coop_menu_resume();sound(0x32);return 1;
        }
    }
    /* RTS into a native wait and back here. The caller's real return stays
     * below these two temporary frames, including in current-build states. */
    CycModRegs r;cyc_mod_regs(&r);
    if(r.s<4){M.active=0;mm2_coop_menu_resume();return 1;}
    uint8_t sp=(uint8_t)(r.s-4);
    unsigned waits[2]={NMI_WAIT-1,addr-1};
    for(int i=0;i<2;i++) {
        POKE((uint16_t)(0x100|(uint8_t)(sp+1+i*2)),(uint8_t)waits[i]);
        POKE((uint16_t)(0x100|(uint8_t)(sp+2+i*2)),(uint8_t)(waits[i]>>8));
    }
    r.s=sp;cyc_mod_set_regs(&r);return 1;
}
static void input(void *ctx,uint8_t buttons[2]) {
    (void)ctx;
    if(!mm2_coop_enabled())return;
    for(int seat=0;seat<2;seat++) {
        uint8_t held=reverse(nes_input_seat(seat+1));
        if(!M.active && !M.pending && (held&~M.held[seat]&BTN_START) && mm2_coop_menu_ready(seat))
            M.pending=(uint8_t)(seat+1);
        M.held[seat]=held;
    }
    if(!M.active && mm2_scene_get()!=MM2_SCENE_STAGE){M.pending=0;return;}
    /* The native game owns one controller. Either seat can request its pause
     * entry without lending that seat's movement to the current anchor. */
    if(M.active)buttons[0]=buttons[1]=0;
    else if(M.pending)buttons[0]=0x10; /* host NES byte: Start */
    else buttons[0]&=(uint8_t)~0x10; /* held resume cannot reopen the native menu */
}
static void power(void *ctx) {(void)ctx;memset(&M,0,sizeof M);}
static int get(uint8_t *out,int cap) {
    if(cap<sizeof M)return -1;memcpy(M.magic,"CM01",4);M.on=(uint8_t)mm2_coop_enabled();
    memcpy(out,&M,sizeof M);return sizeof M;
}
static int valid(const uint8_t *in,int len) {
    if(!len)return !mm2_coop_enabled();if(!in || len!=sizeof M)return 0;
    Menu n;memcpy(&n,in,sizeof n);
    return !memcmp(n.magic,"CM01",4) && n.on==mm2_coop_enabled() && n.active<=1 && n.owner<2 &&
        n.pending<=2 && (!n.active || !n.pending) && n.cursor[0]<=TANK && n.cursor[1]<=TANK &&
        n.repeat[0]<=24 && n.repeat[1]<=24;
}
static int set(const uint8_t *in,int len) {
    if(!valid(in,len))return 0;if(len)memcpy(&M,in,sizeof M);else memset(&M,0,sizeof M);return 1;
}
void mm2_coop_menu_register(void) {
    if(!nes_mod_register_function_entry_plugin("mm2.coop.menu",MENU_ENTRY,menu_hook)) {
        fputs("Co-op menu registration failed\n",stderr);exit(1);
    }
    nes_mod_set_function_hook_enabled("mm2.coop.menu",mm2_coop_enabled());
    nes_mod_register_savestate_hook("mm2.coop.menu",get,set);
    nes_mod_register_savestate_validator("mm2.coop.menu",valid);
}
const CycHostExtras *mm2_coop_menu_extras(void) {
    static const CycHostExtras e={.power_on=power,.input=input};return &e;
}
int mm2_coop_menu_json(char *out,int cap) {
    return snprintf(out,cap,"\"coop_menu\":{\"active\":%d,\"owner\":%d,\"pending\":%d,\"cursor\":[%d,%d],\"tanks\":%d,\"opens\":[%llu,%llu],\"uses\":[%llu,%llu],\"selections\":[%llu,%llu]}",
        mm2_coop_menu_active(),M.owner,M.pending,M.cursor[0],M.cursor[1],RAM(0xA7),
        (unsigned long long)M.opens[0],(unsigned long long)M.opens[1],
        (unsigned long long)M.tanks[0],(unsigned long long)M.tanks[1],
        (unsigned long long)M.selections[0],(unsigned long long)M.selections[1]);
}

/* Small text glyphs and geometric meters; no source-game graphics are stored. */
static const uint8_t glyphs[][5]={
    {0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},
    {0x3E,0x41,0x49,0x49,0x7A},{0x7F,0x08,0x08,0x08,0x7F},{0x41,0x41,0x7F,0x41,0x41},
    {0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},{0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},
    {0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},{0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x62,0x51,0x49,0x49,0x46},
    {0x22,0x41,0x49,0x49,0x36},{0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},
    {0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},
    {0x06,0x49,0x49,0x29,0x1E},{0x00,0x41,0x22,0x14,0x08},{0x14,0x08,0x3E,0x08,0x14},
    {0x00,0x36,0x36,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},{0x08,0x08,0x08,0x08,0x08}
};
static void pixel(uint32_t *out,int W,int H,int x,int y,uint32_t c) {
    if(x>=0&&x<W&&y>=0&&y<H)out[y*W+x]=c;
}
static void text(uint32_t *out,int W,int H,int x,int y,const char *s,uint32_t color) {
    for(;*s;s++,x+=6) {
        int g=*s>='A'&&*s<='Z'?*s-'A':*s>='0'&&*s<='9'?26+*s-'0':
            *s=='>'?36:*s=='*'?37:*s==':'?38:*s=='/'?39:*s=='-'?40:-1;
        if(g<0)continue;
        for(int a=0;a<5;a++)for(int b=0;b<7;b++)if(glyphs[g][a]&(1u<<b))pixel(out,W,H,x+a,y+b,color);
    }
}
static void meter(uint32_t *out,int W,int H,int x,int y,int value,uint32_t color) {
    if(value<0)value=0;if(value>28)value=28;
    for(int a=0;a<28;a++)for(int b=0;b<5;b++)pixel(out,W,H,x+a*2,y+b,a<value?color:0xFF34404Cu);
}
void mm2_coop_menu_draw(uint32_t *out,int W,int H,int own) {
    if(!mm2_coop_menu_active())return;
    int seat=own<0?M.owner:own,x=(W-224)/2,y=10;
    uint32_t accent=mm2_coop_character(seat)?0xFFFF9292u:0xFF73C8FFu;
    for(int py=y;py<230;py++)for(int px=x;px<x+224;px++) {
        if(px<0||px>=W||py>=H)continue;uint32_t c=out[py*W+px];
        out[py*W+px]=0xFF000000u|((((c>>16)&255)/5+8)<<16)|((((c>>8)&255)/5+12)<<8)|((c&255)/5+24);
    }
    text(out,W,H,x+12,18,mm2_coop_character(seat)?"PROTO MAN":"MEGA MAN",accent);
    text(out,W,H,x+12,31,"HP",0xFFFFFFFFu);meter(out,W,H,x+36,32,mm2_coop_read(seat,A_obj_hp),accent);
    static const char *names[]={"BUSTER","ATOMIC FIRE","AIR SHOOTER","LEAF SHIELD","BUBBLE LEAD","QUICK BOOMERANG","TIME STOPPER","METAL BLADE","CRASH BOMBER","ITEM 1","ITEM 2","ITEM 3","E-TANK"};
    int equipped=mm2_coop_read(seat,Z_weapon);
    for(int id=0;id<=TANK;id++) {
        int row=47+id*11,available=acquired(id);uint32_t c=available?0xFFF0F4FFu:0xFF66717Du;
        if(M.cursor[seat]==id)text(out,W,H,x+6,row,">",accent);
        text(out,W,H,x+16,row,names[id],c);
        if(id==equipped)text(out,W,H,x+108,row,"*",accent);
        char count[12];
        if(id==TANK){snprintf(count,sizeof count,"%d",RAM(0xA7));text(out,W,H,x+144,row,count,c);}
        else if(id){int ammo=mm2_coop_read(seat,(uint16_t)(0x9B+id));meter(out,W,H,x+130,row+1,available?ammo:0,accent);if(available)snprintf(count,sizeof count,"%d",ammo);else strcpy(count,"--");text(out,W,H,x+192,row,count,c);}
    }
    text(out,W,H,x+12,195,mm2_coop_menu_ready(seat)?"UP/DOWN CHOOSE  A USE":"PLAYER UNAVAILABLE",0xFFCDD9E8u);
    text(out,W,H,x+12,208,seat==M.owner?"START RESUME":"WAIT FOR OTHER PLAYER",accent);
    text(out,W,H,x+12,220,"E-TANK STOCK IS SHARED",0xFFCDD9E8u);
}
