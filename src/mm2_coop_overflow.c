/* Only Copipi ($3C) has an overflow home. Its $AD30 handler reads its own
 * countdown/aim state and the player, with no parent or sibling slot lookup.
 * The neighbouring $3D handler DOES have a live parent index and stays pinned.
 * Parents, authored actors and scene objects always keep their native slots. */
#include "mm2_coop_overflow.h"
#include "mm2_coop_spawn.h"
#include "mm2_coop.h"
#include "mm2_ws.h"
#include "mod_function_hooks.h"
#include "mod_savestate.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { CAPACITY=8, SLOT_BYTES=22, BORROW_SLOT=31, F_PTR=6, F_FLAG=7, F_SCREEN=8, F_X=9,
       F_ANIM_LO=18, F_ANIM_HI=19 };
/* Metadata, standing state, and every member of the native parallel arrays. */
static const uint16_t fields[SLOT_BYTES]={0x100,0x110,0x120,0x130,0x160,0x170,
    0x410,0x430,0x450,0x470,0x490,0x4B0,0x4D0,0x4F0,
    0x610,0x630,0x650,0x670,0x690,0x6B0,0x6D0,0x6F0};
typedef struct {uint8_t byte[SLOT_BYTES];} Slot;
typedef struct {Slot body;uint32_t serial,updated,spilled;uint8_t used;} Actor;
typedef struct {
    char magic[4];uint32_t epoch,serial;
    Actor actor[CAPACITY];Slot resident;
    uint8_t passed[16],lineage[16],borrowing,index,borrow_items,resident_lineage;
    uint64_t spills,updates,promoted,retired,waits,unsupported,failures;
    uint64_t deaths,drops;
    uint32_t peak_actors,peak_chicks;
} Overflow;
static Overflow O;

static void capture(Slot *out,int slot) {
    for(int i=0;i<SLOT_BYTES;i++)out->byte[i]=RAM((uint16_t)(fields[i]+slot-16));
}
static void project(const Slot *in,int slot) {
    for(int i=0;i<SLOT_BYTES;i++)POKE((uint16_t)(fields[i]+slot-16),in->byte[i]);
}
static int exists(const Actor *a) {return a->used&&(a->body.byte[F_FLAG]&128);}
static int position(const Slot *s) {return (s->byte[F_SCREEN]<<8)|s->byte[F_X];}
static int eligible(int slot) {
    int type=RAM(RAM_aobject_pointer+slot);
    return (RAM(RAM_aobject_flag+slot)&128) && (type==0x3C||(type==6&&O.lineage[slot-16])) &&
        RAM(0x100+slot-16)==255 && RAM(0x130+slot-16)==255;
}
/* Tag before the handler, so a chick born and killed in the same loop retains
 * its provenance. A different live object in that slot clears it immediately. */
void mm2_coop_overflow_actor(int slot) {
    if(!mm2_coop_enabled()||cyc_mod_isolated()||slot<16||slot>=32)return;
    int type=RAM(RAM_aobject_pointer+slot),anon=RAM(0x100+slot-16)==255&&RAM(0x130+slot-16)==255;
    if(!(RAM(RAM_aobject_flag+slot)&128)||!anon||(type!=0x3C&&type!=6))O.lineage[slot-16]=0;
    else if(type==0x3C)O.lineage[slot-16]=1;
}
static int available(void) {
    for(int i=0;i<CAPACITY;i++)if(!exists(&O.actor[i]))return i;
    return -1;
}
static int count(void) {int n=0;for(int i=0;i<CAPACITY;i++)n+=exists(&O.actor[i]);return n;}
static int items(void) {
    int n=0;for(int slot=16;slot<32;slot++)if((RAM(RAM_aobject_flag+slot)&128)&&
        RAM(RAM_aobject_pointer+slot)>=0x76&&RAM(RAM_aobject_pointer+slot)<=0x7B)n++;
    return n;
}
void mm2_coop_overflow_reset(void) {memset(&O,0,sizeof O);}
void mm2_coop_overflow_abort(void) {
    if(!O.borrowing||cyc_mod_isolated())return;
    Actor *a=&O.actor[O.index];capture(&a->body,BORROW_SLOT);a->updated=O.epoch;
    if(!(a->body.byte[F_FLAG]&128))a->used=0;
    project(&O.resident,BORROW_SLOT);O.lineage[BORROW_SLOT-16]=O.resident_lineage;
    O.borrowing=0;
}

/* Retire against the same rectangles as resident actors. Authored spawns get
 * first claim on native space; promotion waits until an overflow AI turn. */
void mm2_coop_overflow_sync(void) {
    if(!mm2_coop_enabled()||O.borrowing)return;
    for(int i=0;i<CAPACITY;i++) {
        Actor *a=&O.actor[i];if(!exists(a)){a->used=0;continue;}
        if(!mm2_coop_sim_contains(position(&a->body))) {a->used=0;O.retired++;continue;}
    }
}
static void promote(void) {
    for(int i=0;i<CAPACITY;i++) {
        Actor *a=&O.actor[i];if(!exists(a)||a->spilled==O.epoch||a->updated!=O.epoch)continue;
        for(int slot=16;slot<32;slot++)if(!(RAM(RAM_aobject_flag+slot)&128)) {
            project(&a->body,slot);O.lineage[slot-16]=1;a->used=0;O.promoted++;break;
        }
    }
}
static void peaks(void) {
    unsigned actors=0,chicks=0;
    for(int slot=16;slot<32;slot++)if(RAM(RAM_aobject_flag+slot)&128) {
        actors++;chicks+=RAM(RAM_aobject_pointer+slot)==0x3C;
    }
    for(int i=0;i<CAPACITY;i++)if(exists(&O.actor[i])) {
        actors++;chicks+=O.actor[i].body.byte[F_PTR]==0x3C;
    }
    if(actors>O.peak_actors)O.peak_actors=actors;
    if(chicks>O.peak_chicks)O.peak_chicks=chicks;
}
static int loop_begin(uint16_t site) {
    (void)site;if(!mm2_coop_enabled()||cyc_mod_isolated())return 0;
    if(O.borrowing){O.failures++;return 0;}
    if(!++O.epoch){O.epoch=1;for(int i=0;i<CAPACITY;i++)O.actor[i].updated=0;}
    memset(O.passed,0,sizeof O.passed);return 0;
}
static int clean(uint16_t site) {
    (void)site;
    if(mm2_coop_enabled()&&!cyc_mod_isolated())mm2_coop_overflow_reset();
    return 0;
}
static int allocate(uint16_t site) {
    (void)site;if(!mm2_coop_enabled()||cyc_mod_isolated())return 0;
    int free=0;
    for(int slot=16;slot<32;slot++)if(!(RAM(RAM_aobject_flag+slot)&128)){O.lineage[slot-16]=0;free=1;}
    if(free)return 0;
    int i=available();if(i<0){O.unsupported++;return 0;}
    int current=RAM(RAM_zsprites_pointer)&31;
    /* Highest free native slot remains the original allocator's rule. Spill
     * only anonymous chicks; never move the executing actor or a parent. */
    for(int slot=31;slot>=16;slot--)if(slot!=current&&eligible(slot)) {
        Actor *a=&O.actor[i];capture(&a->body,slot);a->used=1;a->serial=++O.serial;
        a->spilled=O.epoch;
        a->updated=O.passed[slot-16]?O.epoch:O.epoch-1;
        POKE(RAM_aobject_flag+slot,0);POKE(0x100+slot-16,255);POKE(0x130+slot-16,255);
        O.lineage[slot-16]=0;
        O.spills++;return 0;
    }
    O.unsupported++;return 0;
}
/* Pipi's counted-existence query must see chicks in both storage locations;
 * otherwise spilling them would defeat its native two-chick spawn guard. */
static int counted(uint16_t site) {
    (void)site;if(!mm2_coop_enabled()||cyc_mod_isolated())return 0;
    CycModRegs r;cyc_mod_regs(&r);if(r.a!=0x3C)return 0;
    int n=0;for(int i=0;i<CAPACITY;i++)if(exists(&O.actor[i])&&O.actor[i].body.byte[F_PTR]==0x3C)n++;
    if(!n)return 0;
    int limit=RAM(1);POKE(0,r.a);
    if(n>=limit){POKE(1,0);r.p|=1;cyc_mod_set_regs(&r);return 1;}
    POKE(1,(uint8_t)(limit-n));return 0;
}
/* The native hatch is two fragments followed by eight chicks. Reserve enough
 * combined storage before permitting an egg turn under exceptional pressure.
 * Native children keep running and free space; the pending egg is serialized. */
int mm2_coop_overflow_wait(int slot) {
    if(!mm2_coop_enabled()||slot<16||RAM(RAM_aobject_pointer+slot)!=0x3A)return 0;
    int free=0,movable=0;
    for(int k=16;k<32;k++){free+=!(RAM(RAM_aobject_flag+k)&128);movable+=k!=slot&&eligible(k);}
    if(free+CAPACITY-count()>=10 && free+movable>=3)return 0;
    O.waits++;return 1;
}
int mm2_coop_overflow_next(uint16_t site) {
    if(!mm2_coop_enabled()||cyc_mod_isolated())return 0;
    CycModRegs r;cyc_mod_regs(&r);int slot=RAM(RAM_zsprites_pointer)&31;
    if(O.borrowing) {
        Actor *a=&O.actor[O.index];int old=a->body.byte[F_PTR];
        capture(&a->body,BORROW_SLOT);a->updated=O.epoch;
        if(old==0x3C&&a->body.byte[F_PTR]==6) {
            O.deaths++;int after=items();if(after>O.borrow_items)O.drops+=(unsigned)(after-O.borrow_items);
        }
        if(!(a->body.byte[F_FLAG]&128))a->used=0;
        project(&O.resident,BORROW_SLOT);O.lineage[BORROW_SLOT-16]=O.resident_lineage;
        O.borrowing=0;O.updates++;
    } else {
        if(slot>=16)O.passed[slot-16]=1;
        if(slot!=BORROW_SLOT)return 0;
    }
    int next=-1;
    for(int i=0;i<CAPACITY;i++)if(exists(&O.actor[i])&&O.actor[i].updated!=O.epoch&&
        (next<0||O.actor[i].serial<O.actor[next].serial))next=i;
    peaks();
    if(next<0){promote();return 0;}
    if(r.s<2){O.failures++;return 0;}
    capture(&O.resident,BORROW_SLOT);O.resident_lineage=O.lineage[BORROW_SLOT-16];
    project(&O.actor[next].body,BORROW_SLOT);O.lineage[BORROW_SLOT-16]=1;
    O.borrow_items=(uint8_t)items();
    O.index=(uint8_t)next;O.borrowing=1;
    /* Handling a hook performs RTS. Its two-byte continuation re-enters the
     * original per-slot loop without running any other native actor again. */
    unsigned target=(site==0x92E7?0x92A4:0x926D)-1;
    r.s-=2;POKE(0x100|(uint8_t)(r.s+1),(uint8_t)target);POKE(0x100|(uint8_t)(r.s+2),(uint8_t)(target>>8));
    r.x=BORROW_SLOT;cyc_mod_set_regs(&r);return 1;
}
void mm2_coop_overflow_draw(void) {
    if(!mm2_coop_enabled()||cyc_mod_isolated()||O.borrowing||mm2_scene_get()!=MM2_SCENE_STAGE)return;
    for(int i=0;i<CAPACITY;i++) {
        Actor *a=&O.actor[i];if(!exists(a))continue;
        if(!cyc_mod_isolate_begin()){O.failures++;return;}
        project(&a->body,BORROW_SLOT);int x=position(&a->body),cam=camera16();
        POKE(RAM_zscreen_xcoord,(uint8_t)(x-128));POKE(RAM_zscreen_id,(uint8_t)((x-128)>>8));
        POKE(RAM_zsprites_pointer,BORROW_SLOT);POKE(6,0);
        CycModRegs r;cyc_mod_regs(&r);r.x=BORROW_SLOT;
        int ok=cyc_mod_call(RAM(0xAA)?0xCDBF:0xCEF9,&r);
        if(ok) {
            capture(&a->body,BORROW_SLOT);
            int n=RAM(6)/4;
            for(int p=0;p<n;p++)if(RAM(RAM_OAM+p*4)<239)
                mm2_sprites_world_extra(x-cam+(int)RAM(RAM_OAM+p*4+3)-128,RAM(RAM_OAM+p*4),
                    RAM(RAM_OAM+p*4+1),RAM(RAM_OAM+p*4+2));
        } else O.failures++;
        cyc_mod_isolate_end();
        if(!(a->body.byte[F_FLAG]&128))a->used=0;
    }
}
int mm2_coop_overflow_json(char *out,int cap) {
    int first=-1;for(int i=0;i<CAPACITY;i++)if(exists(&O.actor[i])&&(first<0||O.actor[i].serial<O.actor[first].serial))first=i;
    const Slot *s=first<0?NULL:&O.actor[first].body;
    return snprintf(out,cap,"\"overflow\":{\"actors\":%d,\"capacity\":%d,\"spills\":%llu,\"updates\":%llu,\"promoted\":%llu,\"retired\":%llu,\"waits\":%llu,\"unsupported\":%llu,\"failures\":%llu,\"peak_actors\":%u,\"peak_chicks\":%u,\"deaths\":%llu,\"drops\":%llu,\"first\":[%d,%d,%d,%d]}",
        count(),CAPACITY,(unsigned long long)O.spills,(unsigned long long)O.updates,(unsigned long long)O.promoted,
        (unsigned long long)O.retired,(unsigned long long)O.waits,(unsigned long long)O.unsupported,(unsigned long long)O.failures,
        O.peak_actors,O.peak_chicks,(unsigned long long)O.deaths,(unsigned long long)O.drops,
        s?s->byte[F_PTR]:0,s?position(s):0,s?s->byte[11]:0,s?s->byte[20]:0);
}
static int save(uint8_t *out,int cap) {if(cap<sizeof O)return -1;memcpy(O.magic,"OV03",4);memcpy(out,&O,sizeof O);return sizeof O;}
static int valid(const uint8_t *in,int len) {
    if(!in||len!=sizeof O||memcmp(in,"OV03",4))return 0;
    Overflow o;memcpy(&o,in,sizeof o);
    if(o.borrowing>1||o.index>=CAPACITY)return 0;
    for(int i=0;i<CAPACITY;i++)if(o.actor[i].used>1)return 0;
    for(int i=0;i<16;i++)if(o.lineage[i]>1)return 0;
    return 1;
}
static int load(const uint8_t *in,int len) {
    if(!len){mm2_coop_overflow_reset();return 1;}
    if(!valid(in,len))return 0;memcpy(&O,in,sizeof O);return 1;
}
void mm2_coop_overflow_register(void) {
    nes_mod_register_function_entry_plugin("mm2.coop.world-clean",0x9220,clean);
    nes_mod_register_function_entry_plugin("mm2.coop.enemies-loop",0x925B,loop_begin);
    nes_mod_register_function_entry_plugin("mm2.coop.world-allocate",0xDA43,allocate);
    nes_mod_register_function_entry_plugin("mm2.coop.world-count",0x96CF,counted);
    nes_mod_register_savestate_hook("mm2.coop.overflow",save,load);
    nes_mod_register_savestate_validator("mm2.coop.overflow",valid);
}
