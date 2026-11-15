/* Host-sealed simulation choices; per-peer presentation remains local. */
#include "mm2_net.h"
#include "mm2_coop.h"
#include "mm2_proto.h"
#include "mm2_bp.h"
#include "mm2_ws.h"
#include "mm2_weapons.h"
#include "mm2_slowdown.h"
#include "cyc_core.h"
#include "cyc_video.h"
#include "cyc_session.h"
#include "mod_runtime.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static int s_sealed,s_applying,s_width=256;
static unsigned s_cli;
int mm2_net_locked(void){return s_sealed&&!s_applying;}
int mm2_net_sealed(void){return s_sealed;}
int mm2_net_simulation_width(int local){return s_sealed?s_width:local;}
void mm2_net_note_option(const char *name) {
    if(!strcmp(name,"--coop")||!strcmp(name,"--coop-view")||!strcmp(name,"--coop-p1")||!strcmp(name,"--coop-wait-both")||!strcmp(name,"--coop-separate-etanks"))s_cli|=1u;
    if(!strcmp(name,"--protoman")||!strcmp(name,"--proto-mode"))s_cli|=2u;
    if(!strcmp(name,"--slide")||!strcmp(name,"--charge"))s_cli|=4u;
    if(!strcmp(name,"--weapon-cycle"))s_cli|=8u;
    if(!strncmp(name,"--widescreen",12)||!strcmp(name,"--no-flicker"))s_cli|=16u;
    if(!strcmp(name,"--mm2-slowdown"))s_cli|=32u;
    if(!strcmp(name,"--coop-test-poke")||!strcmp(name,"--mm2bp-toggle"))s_cli|=64u;
}
#ifdef NESRECOMP_NET
#include "cyc_net.h"
#include "nes_netplay.h"
#include "nes_netplay_identity.h"
#ifdef CYC_WITH_RECOMP_UI
#include "recomp_launcher.h"
#endif
#ifndef MM2_NETPLAY_QUALIFIED
#define MM2_NETPLAY_QUALIFIED 0
#endif
typedef struct {
    int coop,independent,roster,proto,shield,damage,recoil,shots;
    int slide,charge,weapons,wide,spawns,flicker,hud,lines,wait_both,separate_etanks;
} Settings;
static Settings s_offer,s_offline;
static int s_saved;
static const char PROTO[]="mega-man-2-usa.character.protoman";
static const char COOP[]="mega-man-2-usa.coop";
static int selected(const char *p,const char *f){return nes_mod_feature_selected(p,f)!=0;}
static int option_is(const char *p,const char *f,const char *key,const char *want,const char *def) {
    char value[32];if(!nes_mod_option_value(p,f,key,value,sizeof value))snprintf(value,sizeof value,"%s",def);return !strcmp(value,want);
}
static Settings current(void) {
    uint8_t proto[5];mm2_proto_settings(proto);
    Settings c={mm2_coop_enabled(),mm2_coop_independent(),mm2_coop_roster(),proto[0],proto[1],proto[2],proto[3],proto[4],
        g_bp.slide,g_bp.charge,mm2_weapons_enabled(),g_mm2_enabled,g_mm2_spawns,g_mm2_flicker_free,g_mm2_hud_edges,(int)mm2_slowdown_lines(),mm2_coop_wait_both(),mm2_coop_separate_etanks()};
    return c;
}
static Settings offer(void) {
    Settings c=current();if(!cyc_session_mods_enabled())return c;
    if(!(s_cli&2)) {
        c.proto=selected(PROTO,"protoman");c.shield=option_is(PROTO,"protoman","mode","protoman","megaman");
        c.damage=1+c.shield;c.recoil=1;c.shots=3-c.shield;
    }
    if(!(s_cli&1)) {
        c.coop=selected(COOP,"coop");
        c.independent=!option_is(COOP,"coop","coop-view","shared","shared");
        c.roster=option_is(COOP,"coop","player-one","protoman","megaman");
        c.wait_both=option_is(COOP,"coop","wait-both","true","false");
        c.separate_etanks=option_is(COOP,"coop","separate-etanks","true","true");
    }
    if(!(s_cli&4)){c.slide=selected("mega-man-2-usa.backport.mm4","slide");c.charge=selected("mega-man-2-usa.backport.mm4","charge");}
    if(!(s_cli&8))c.weapons=selected("mega-man-2-usa.enhancement.weapons","weapons");
    if(!(s_cli&16)) {
        c.wide=selected("mega-man-2-usa.enhancement.widescreen","widescreen");
        c.spawns=option_is("mega-man-2-usa.enhancement.widescreen","widescreen","spawns","classic","widened")?MM2_SPAWN_CLASSIC:MM2_SPAWN_WIDENED;
        c.hud=!option_is("mega-man-2-usa.enhancement.widescreen","widescreen","hud","center","edges");
        c.flicker=selected("mega-man-2-usa.enhancement.noflicker","noflicker");
    }
    if(!(s_cli&32))c.lines=selected("mega-man-2-usa.enhancement.slowdown","slowdown")?262:0;
    return c;
}
static int catalog_supported(void) {
    if(!cyc_session_mods_enabled())return 1;
#ifdef CYC_WITH_RECOMP_UI
    const RecompLauncherCModProvider *p=nes_mod_runtime_launcher_provider_c();
    if(!p||!p->feature_count||!p->feature_get)return 0;
    static const char *known[][2]={
        {"mega-man-2-usa.coop","coop"},{"mega-man-2-usa.character.protoman","protoman"},{"mega-man-2-usa.backport.mm4","slide"},{"mega-man-2-usa.backport.mm4","charge"},
        {"mega-man-2-usa.enhancement.weapons","weapons"},{"mega-man-2-usa.enhancement.widescreen","widescreen"},
        {"mega-man-2-usa.enhancement.noflicker","noflicker"},{"mega-man-2-usa.enhancement.slowdown","slowdown"},{"nesrecomp.developer.replay","replay-capture"}};
    for(int i=0;i<p->feature_count(p->ctx);i++) {
        RecompLauncherCModFeature f;if(!p->feature_get(p->ctx,i,&f))return 0;if(!f.enabled)continue;
        int found=0;for(unsigned j=0;j<sizeof known/sizeof *known;j++)if(!strcmp(f.package_id,known[j][0])&&!strcmp(f.id,known[j][1]))found=1;
        if(!found){fprintf(stderr,"[netplay] unqualified selected feature: %s/%s\n",f.package_id,f.id);return 0;}
    }
    return 1;
#else
    return 0;
#endif
}
static int sources(Settings c) {
    char why[160];uint8_t hash[32];
    if(!catalog_supported())return 0;
    if((c.slide||c.charge)&&!g_mm4.prg) {
        const char *donor=nes_mod_netplay_external_rom_path("mega-man-2-usa.backport.mm4",c.slide?"slide":"charge","mm4-usa");
        if(!mm4_donor_load(donor,why,sizeof why)) {
            fprintf(stderr,"[netplay] Mega Man 4 source: %s\n",why);return 0;
        }
    }
    if(c.proto&&!mm2_proto_source_hash(hash)) {
        if(!mm2_proto_load(NULL,why,sizeof why)){fprintf(stderr,"[netplay] Proto Man source: %s\n",why);return 0;}
    }
    return 1;
}
static int describe(Settings c,char *out,int cap) {
    return snprintf(out,cap,"3:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d",c.coop,c.independent,c.roster,c.proto,c.shield,c.damage,c.recoil,c.shots,
        c.slide,c.charge,c.weapons,c.wide,c.spawns,c.flicker,c.hud,c.lines,c.wait_both,c.separate_etanks);
}
static int settings_get(char *out,int cap){return describe(current(),out,cap);}
static int settings_offer(char *out,int cap){s_offer=offer();return describe(s_offer,out,cap);}
static void apply(Settings c) {
    s_applying=1;
    mm2_proto_set(c.proto,c.shield);
    mm2_bp_set_feature(0,c.slide);mm2_bp_set_feature(1,c.charge);mm2_weapons_set(c.weapons);
    char aspect[32];const char *local_aspect=NULL;
    if(cyc_session_mods_enabled() && !(s_cli&16) && nes_mod_option_value("mega-man-2-usa.enhancement.widescreen","widescreen","aspect",aspect,sizeof aspect))local_aspect=aspect;
    mm2_ws_set_mod_enabled(c.wide);mm2_ws_configure(local_aspect,c.spawns==MM2_SPAWN_CLASSIC?"classic":"widened",c.hud?"edges":"center");
    mm2_noflicker_set(c.flicker);mm2_slowdown_set((unsigned)c.lines);
    int view=mm2_coop_view_mode();
    if(cyc_session_mods_enabled() && !(s_cli&1)) {
        char v[16];if(nes_mod_option_value(COOP,"coop","coop-view",v,sizeof v))
            view=!strcmp(v,"split")?1:!strcmp(v,"p1")?2:!strcmp(v,"p2")?3:0;
    }
    if(c.independent&&!view)view=nes_netplay_local_slot()==1?3:2;
    if(!c.independent)view=0;
    mm2_coop_configure(c.coop,c.independent,c.roster,view,c.wait_both,c.separate_etanks);
    s_applying=0;
}
static int settings_apply(const char *value) {
    Settings c;int version=0,n=0;
    if(s_cli&64){fprintf(stderr,"[netplay] scheduled QA mutations require local play\n");return 0;}
    if(sscanf(value,"%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d:%d%n",&version,&c.coop,&c.independent,&c.roster,&c.proto,&c.shield,&c.damage,&c.recoil,&c.shots,
        &c.slide,&c.charge,&c.weapons,&c.wide,&c.spawns,&c.flicker,&c.hud,&c.lines,&c.wait_both,&c.separate_etanks,&n)!=19||value[n]||version!=3)return 0;
    if(c.coop<0||c.coop>1||c.independent<0||c.independent>1||c.roster<0||c.roster>1||c.proto<0||c.proto>1||c.shield<0||c.shield>1||
       c.wait_both<0||c.wait_both>1||c.separate_etanks<0||c.separate_etanks>1||c.damage!=1+c.shield||c.recoil!=1||c.shots!=3-c.shield||c.slide<0||c.slide>1||c.charge<0||c.charge>1||c.weapons<0||c.weapons>1||
       c.wide<0||c.wide>1||(c.spawns!=MM2_SPAWN_CLASSIC&&c.spawns!=MM2_SPAWN_WIDENED)||c.flicker<0||c.flicker>1||c.hud<0||c.hud>1||c.lines<0||c.lines>262||
       (c.coop&&!c.proto)||(c.independent&&c.coop&&s_width!=256)||!sources(c))return 0;
    if(!c.coop){fprintf(stderr,"[netplay] enable two-player co-op before opening an MM2 room\n");return 0;}
    if(!s_saved){s_offline=current();s_saved=1;}
    if(!getenv("NES_NET_INPUT_PLAYER")) {
        char input[16]="seat";if(cyc_session_mods_enabled())nes_mod_option_value(COOP,"coop","online-input",input,sizeof input);
        nes_netplay_set_input_player(!strcmp(input,"device1")?0:!strcmp(input,"device2")?1:nes_netplay_local_slot());
    }
    mm2_proto_start_as(1); /* Solo starting choice is not an online simulation input. */
    apply(c);s_sealed=1;nes_netplay_require_capabilities(c.coop);nes_netplay_require_player_count(2);
#if MM2_NETPLAY_QUALIFIED
    nes_mod_set_local_only("MM2 unqualified simulation profile",0);
    static const char *names[]={"Two-player development","Proto Man","Mega Man 4 slide","Mega Man 4 charged buster","Quick weapon switching","Mega Man 2 slowdown reduction"};
    for(unsigned i=0;i<sizeof names/sizeof *names;i++)nes_mod_set_local_only(names[i],0);
#else
    nes_mod_set_local_only("MM2 unqualified simulation profile",c.coop||c.proto||c.slide||c.charge||c.weapons||c.wide||c.flicker||c.lines);
#endif
    if(cyc_extra_scanlines()!=(unsigned)c.lines)return 0;
    return 1;
}
static void settings_restore(void) {
    s_sealed=0;if(s_saved){apply(s_offline);s_saved=0;}
    nes_netplay_require_capabilities(0);nes_netplay_require_player_count(0);nes_netplay_set_input_player(-1);nes_mod_set_local_only("MM2 unqualified simulation profile",0);s_cli=0;
}
static int timing_get(char *out,int cap){return snprintf(out,cap,"%d:%u",(int)cyc_region(),cyc_extra_scanlines());}
static int timing_offer(char *out,int cap){Settings c=offer();return snprintf(out,cap,"%d:%d",(int)cyc_region(),c.lines);}
static int timing_apply(const char *v){int region;unsigned lines;char tail;if(sscanf(v,"%d:%u%c",&region,&lines,&tail)!=2||region!=(int)cyc_region()||lines>262)return 0;return cyc_set_extra_scanlines(lines);}
static int width_get(char *out,int cap){return snprintf(out,cap,"%d",s_sealed?s_width:(mm2_coop_independent()?256:cyc_video_width()));}
static int width_offer(char *out,int cap) {
    Settings c=offer();int w=256;
    if(c.coop&&c.independent)w=256;
    else if(c.wide){w=cyc_video_width();if(w<=256)w=426;}
    return snprintf(out,cap,"%d",w);
}
static int width_apply(const char *v) {
    char *end;long w=strtol(v,&end,10);if(end==v||*end||w<256||w>CYC_VIDEO_MAX_WIDTH||(w&1))return 0;s_width=(int)w;return 1;
}
static void hex(const uint8_t d[32],char out[65]) {for(int i=0;i<32;i++)snprintf(out+i*2,3,"%02x",d[i]);}
static int sheet_describe(Settings c,char *out,int cap) {
    uint8_t d[32];if(!c.proto)return snprintf(out,cap,"-");
    if(!sources(c)||!mm2_proto_source_hash(d))return snprintf(out,cap,"unavailable");
    char h[65];hex(d,h);return snprintf(out,cap,"%s",h);
}
static int donor_describe(Settings c,char *out,int cap) {
    if(!c.slide&&!c.charge)return snprintf(out,cap,"-");
    if(!sources(c))return snprintf(out,cap,"unavailable");
    uint8_t d[32];char h[65];nes_sha256(g_mm4.prg,MM4_PAYLOAD_SIZE,d);hex(d,h);return snprintf(out,cap,"%s",h);
}
static int sheet_get(char *out,int cap){return sheet_describe(current(),out,cap);}
static int donor_get(char *out,int cap){return donor_describe(current(),out,cap);}
static int sheet_offer(char *out,int cap){return sheet_describe(s_offer,out,cap);}
static int donor_offer(char *out,int cap){return donor_describe(s_offer,out,cap);}
static int sheet_apply(const char *v){char actual[96];sheet_get(actual,sizeof actual);return !strcmp(v,actual);}
static int donor_apply(const char *v){char actual[96];donor_get(actual,sizeof actual);return !strcmp(v,actual);}
NES_MOD_CONSTRUCTOR(register_mm2_net_profile) {
    nes_runner_register_session_keys();
    nes_netplay_session_register("timing",timing_get,timing_apply,NULL);nes_netplay_session_set_offer("timing",timing_offer);
    nes_netplay_session_register("vw",width_get,width_apply,NULL);nes_netplay_session_set_offer("vw",width_offer);
    nes_netplay_session_register("mm2",settings_get,settings_apply,settings_restore);nes_netplay_session_set_offer("mm2",settings_offer);
    nes_netplay_session_register("sheet",sheet_get,sheet_apply,NULL);nes_netplay_session_set_offer("sheet",sheet_offer);
    nes_netplay_session_register("donor",donor_get,donor_apply,NULL);nes_netplay_session_set_offer("donor",donor_offer);
}
#endif
