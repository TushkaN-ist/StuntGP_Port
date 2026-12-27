// Native Vita transport for the PSP SGPN protocol. One physical socket per
// race. The game loop polls the radio and the system dialog asynchronously.
#include "vita_net_link.hpp"
#include <psp2/apputil.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/netcheck_dialog.h>
#include <psp2/pspnet_adhoc.h>
#include <psp2/sysmodule.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace sgplink {
namespace {
// Match the product type, all nine product bytes, and the zero-padded
// group name used by SGP_PSP/play/link.cpp. The VPK title ID is separate.
constexpr char product[]="SGPP00001";
constexpr char group[]="STUNTGP";
static_assert(sizeof product-1==SCE_NET_ADHOCCTL_ADHOCID_LEN);
static_assert(sizeof group<=SCE_NET_ADHOCCTL_GROUPNAME_LEN);
constexpr unsigned max_packet=2048;
constexpr int net_pool_bytes=1024*1024;
constexpr unsigned connect_timeout_us=30000000;

struct Endpoint {
    SceNetEtherAddr mac{};
    SceNetSockaddrIn ip{};
    bool used{};
};
struct Link {
    bool adhoc{},host{},relay{},pinned{},candidate{};
    unsigned players{},seat{},inactive{};
    bool net_module{},adhoc_module{},app_util{},ctl{},pdp{},pdp_ctl{},joined{};
    void *pool{};
    int socket=-1;
    unsigned started{};
    unsigned short port{};
    SceNetAdhocctlAdhocId product_id{};
    SceNetAdhocctlGroupName group_name{};
    SceNetCheckDialogParam dialog{};
    SceNetEtherAddr local{};
    Endpoint destination{},from{},peers[6]{};
} link;
std::atomic<bool> checking{};
char message[64]="OFFLINE";

int fail(const char *what,int code=0) {
    if(code)std::snprintf(message,sizeof message,"%s %08X",what,unsigned(code));
    else std::snprintf(message,sizeof message,"%s",what);
    close();
    return -1;
}

bool load(SceSysmoduleModuleId id,bool &owned) {
    if(sceSysmoduleIsLoaded(id)==0)return true;
    const int err=sceSysmoduleLoadModule(id);
    if(err<0){fail("NET MODULE",err);return false;}
    owned=true;
    return true;
}

bool init_network() {
    if(!load(SCE_SYSMODULE_NET,link.net_module))return false;
    // Keep an already running in-process network stack intact. An owned
    // pool stays valid until after the last socket and sceNetTerm().
    void *pool=std::malloc(net_pool_bytes);
    if(!pool){fail("NO NETWORK MEMORY");return false;}
    SceNetInitParam params{pool,net_pool_bytes,0};
    int err=sceNetInit(&params);
    if(err<0) {
        std::free(pool);
        SceNetStatisticsInfo stats{};
        if(sceNetGetStatisticsInfo(&stats,0)<0){fail("NET INIT",err);return false;}
    } else link.pool=pool;
    err=sceNetCtlInit();
    if(err<0) {
        int state=0;
        if(sceNetCtlInetGetState(&state)<0){fail("NET CONTROL",err);return false;}
    } else link.ctl=true;
    return true;
}

bool begin_adhoc() {
    if(!load(SCE_SYSMODULE_PSPNET_ADHOC,link.adhoc_module))return false;
    int err=sceNetAdhocInit();
    if(err<0){fail("AD HOC INIT",err);return false;}
    link.pdp=true;
    link.product_id.type=SCE_NET_ADHOCCTL_ADHOCTYPE_PRODUCT_ID;
    std::memcpy(link.product_id.data,product,sizeof product-1);
    err=sceNetAdhocctlInit(&link.product_id);
    if(err<0){fail("AD HOC CONTROL",err);return false;}
    link.pdp_ctl=true;

    // Vita's PSP compatibility dialog performs the PSP adhocctlConnect
    // operation. Plain ADHOC_CONN would start a Vita IP/P2P group.
    std::memcpy(link.group_name.data,group,sizeof group);
    // Match the system language and confirm button for the Sony dialog.
    // Other startup libraries may already own AppUtil.
    SceAppUtilInitParam app{};
    SceAppUtilBootParam boot{};
    link.app_util=sceAppUtilInit(&app,&boot)>=0;
    SceCommonDialogConfigParam config{};
    sceCommonDialogConfigParamInit(&config);
    int param=0;
    if(sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG,&param)>=0)
        config.language=static_cast<SceSystemParamLang>(param);
    if(sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON,&param)>=0)
        config.enterButtonAssign=static_cast<SceSystemParamEnterButtonAssign>(param);
    sceCommonDialogSetConfigParam(&config);
    sceNetCheckDialogParamInit(&link.dialog);
    link.dialog.mode=SCE_NETCHECK_DIALOG_MODE_PSP_ADHOC_CONN;
    link.dialog.groupName=&link.group_name;
    std::memcpy(link.dialog.npCommunicationId.data,product,sizeof product-1);
    // CONNECT can form a group. Leave the JOIN-only timeout at zero.
    err=sceNetCheckDialogInit(&link.dialog);
    if(err<0){fail("PSP AD HOC DIALOG",err);return false;}
    checking.store(true,std::memory_order_release);
    std::snprintf(message,sizeof message,"JOINING %s",group);
    return true;
}

int poll_adhoc() {
    const auto state=sceNetCheckDialogGetStatus();
    if(state==SCE_COMMON_DIALOG_STATUS_RUNNING)return 0;
    if(state!=SCE_COMMON_DIALOG_STATUS_FINISHED)return fail("AD HOC DIALOG CLOSED");
    SceNetCheckDialogResult result{};
    const int err=sceNetCheckDialogGetResult(&result);
    checking.store(false,std::memory_order_release);
    sceNetCheckDialogTerm();
    if(err<0)return fail("AD HOC RESULT",err);
    if(result.result!=SCE_COMMON_DIALOG_RESULT_OK)
        return result.result<0 ? fail("AD HOC CONNECT",result.result) : fail("AD HOC CANCELLED");
    link.joined=true;
    const int mac=sceNetAdhocctlGetEtherAddr(&link.local);
    if(mac<0)return fail("AD HOC ADDRESS",mac);
    // Some emulators return success for unimplemented PSP networking
    // calls without writing the local MAC. No PDP peer can reply to it.
    const SceNetEtherAddr empty{};
    if(!std::memcmp(link.local.data,empty.data,sizeof empty.data))
        return fail("PSP AD HOC UNAVAILABLE");
    link.socket=sceNetAdhocPdpCreate(&link.local,link.port,32*1024,0);
    if(link.socket<0)return fail("AD HOC SOCKET",link.socket);
    std::memset(link.destination.mac.data,0xff,sizeof link.destination.mac.data);
    std::snprintf(message,sizeof message,"AD HOC %s",group);
    return 1;
}

bool same(const Endpoint &a,const Endpoint &b) {
    if(link.adhoc)return !std::memcmp(a.mac.data,b.mac.data,sizeof a.mac.data);
    return a.ip.sin_port==b.ip.sin_port && a.ip.sin_addr.s_addr==b.ip.sin_addr.s_addr;
}

// Vita and PSP menus can supply leading zeroes. Always read decimal octets.
bool address(const char *ip,SceNetSockaddrIn &out,unsigned short port) {
    if(!ip)return false;
    unsigned value=0;
    for(unsigned i=0;i<4;++i) {
        unsigned octet=0,n=0;
        while(*ip>='0' && *ip<='9') {
            if(++n>3)return false;
            octet=octet*10+unsigned(*ip++-'0');
        }
        if(!n || octet>255 || (i==0 && (!octet || octet>=224)))return false;
        if(i<3 && *ip++!='.')return false;
        value=(value<<8)|octet;
    }
    if(*ip)return false;
    out.sin_len=sizeof out;
    out.sin_family=SCE_NET_AF_INET;
    out.sin_port=sceNetHtons(port);
    out.sin_addr.s_addr=sceNetHtonl(value);
    return true;
}

int poll_udp() {
    int state=0;
    int err=sceNetCtlInetGetState(&state);
    if(err<0)return fail("WIFI STATE",err);
    if(state!=SCE_NETCTL_STATE_CONNECTED)return 0;
    link.socket=sceNetSocket("SGPN",SCE_NET_AF_INET,SCE_NET_SOCK_DGRAM,SCE_NET_IPPROTO_UDP);
    if(link.socket<0)return fail("UDP SOCKET",link.socket);
    const int on=1;
    err=sceNetSetsockopt(link.socket,SCE_NET_SOL_SOCKET,SCE_NET_SO_NBIO,&on,sizeof on);
    if(err<0)return fail("UDP NONBLOCK",err);
    // Only a Direct host binds the advertised port. Other sockets get an
    // ephemeral port, even when several guests share a NAT or a local PC.
    SceNetSockaddrIn local{};
    local.sin_len=sizeof local;
    local.sin_family=SCE_NET_AF_INET;
    local.sin_addr.s_addr=SCE_NET_INADDR_ANY;
    local.sin_port=link.pinned?0:sceNetHtons(link.port);
    err=sceNetBind(link.socket,reinterpret_cast<const SceNetSockaddr *>(&local),sizeof local);
    if(err<0)return fail("UDP BIND",err);
    SceNetCtlInfo info{};
    if(sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS,&info)<0)info.ip_address[0]=0;
    if(link.pinned)std::snprintf(message,sizeof message,"WIFI %.15s",info.ip_address);
    else std::snprintf(message,sizeof message,"HOST %.15s PORT %u",info.ip_address,unsigned(link.port));
    return 1;
}

// Vita returns SCE_NET_ERROR_* directly. Some implementations also return
// -1 and set the socket errno. ICMP errors can arrive during lobby discovery.
bool transient(int error) {
    if(error==-1)error=*sceNetErrnoLoc();
    switch(unsigned(error)) {
    case SCE_NET_ERROR_EWOULDBLOCK: case SCE_NET_EWOULDBLOCK:
    case SCE_NET_ERROR_EINTR: case SCE_NET_EINTR:
    case SCE_NET_ERROR_ENOBUFS: case SCE_NET_ENOBUFS:
    case SCE_NET_ERROR_ECONNRESET: case SCE_NET_ECONNRESET:
    case SCE_NET_ERROR_ECONNREFUSED: case SCE_NET_ECONNREFUSED:
        return true;
    default:return false;
    }
}
}

const char *status() {return message;}
bool dialog_active() noexcept {return checking.load(std::memory_order_acquire);}

void close() {
    if(checking.exchange(false,std::memory_order_acq_rel)) {
        if(sceNetCheckDialogGetStatus()==SCE_COMMON_DIALOG_STATUS_RUNNING)sceNetCheckDialogAbort();
        sceNetCheckDialogTerm();
    }
    if(link.socket>=0) {
        if(link.adhoc)sceNetAdhocPdpDelete(link.socket,0);
        else sceNetSocketClose(link.socket);
    }
    if(link.joined)sceNetCtlAdhocDisconnect();
    if(link.pdp_ctl)sceNetAdhocctlTerm();
    if(link.pdp)sceNetAdhocTerm();
    if(link.app_util)sceAppUtilShutdown();
    if(link.adhoc_module)sceSysmoduleUnloadModule(SCE_SYSMODULE_PSPNET_ADHOC);
    if(link.ctl)sceNetCtlTerm();
    if(link.pool) {
        sceNetTerm();
        std::free(link.pool);
    }
    if(link.net_module)sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);
    link=Link{};
}

bool open(bool adhoc,bool host,const char *ipv4,unsigned port,unsigned /*profile*/,bool relay) {
    close();
    if(!port || port>65535 || (adhoc && relay)){fail("INVALID LINK");return false;}
    link.adhoc=adhoc;
    link.host=host;
    link.relay=relay;
    link.port=static_cast<unsigned short>(port);
    link.pinned=!adhoc && (!host || relay);
    if(!init_network())return false;
    link.started=sceKernelGetProcessTimeLow();
    if(adhoc)return begin_adhoc();
    if(link.pinned && !address(ipv4,link.destination.ip,link.port)) {
        fail("CHECK IP ADDRESS");return false;
    }
    // Wi-Fi profile selection belongs to the Vita system, not the game.
    std::snprintf(message,sizeof message,"WAITING FOR WIFI");
    return true;
}

int poll() {
    if(!link.port)return -1;
    if(link.socket>=0)return 1;
    if(link.adhoc)return dialog_active()?poll_adhoc():-1;
    if(unsigned(sceKernelGetProcessTimeLow()-link.started)>connect_timeout_us)return fail("CHECK WIFI SETTINGS");
    return poll_udp();
}

bool send(const void *data,unsigned bytes) {
    if(link.socket<0 || !data || !bytes || bytes>max_packet)return false;
    if(link.adhoc) {
        const auto write=[&](const SceNetEtherAddr &mac) {
            const int ret=sceNetAdhocPdpSend(link.socket,&mac,link.port,data,int(bytes),0,
                                              SCE_NET_ADHOC_F_NONBLOCK);
            const unsigned err=unsigned(ret);
            if(ret>=0 || err==SCE_ERROR_NET_ADHOC_WOULD_BLOCK)return true;
            // A station can vanish before the race detects its timeout.
            // Keep the socket and the remaining routes alive in that window.
            if(link.players && (err==SCE_ERROR_NET_ADHOC_INVALID_ADDR || err==SCE_ERROR_NET_ADHOC_NOT_CONNECTED ||
                                err==SCE_ERROR_NET_ADHOC_DISCONNECTED || err==SCE_ERROR_NET_ADHOC_NO_ENTRY))return true;
            fail("AD HOC SEND",ret);return false;
        };
        if(!link.host || !link.inactive)return write(link.destination.mac);
        // PPSSPP can lose broadcast delivery when its PRO server exits.
        for(unsigned i=0;i<link.players;++i)
            if(i!=link.seat && !(link.inactive&(1u<<i)) && !write(link.peers[i].mac))return false;
        return true;
    }
    const auto write=[&](const Endpoint &to) {
        const int ret=sceNetSendto(link.socket,data,bytes,SCE_NET_MSG_DONTWAIT,
                                   reinterpret_cast<const SceNetSockaddr *>(&to.ip),sizeof to.ip);
        if(ret==int(bytes) || (ret<0 && transient(ret)))return true;
        fail("UDP SEND",ret);return false;
    };
    if(link.pinned)return write(link.destination);
    for(const auto &to:link.peers)if(to.used && !write(to))return false;
    return true;
}

int receive(void *data,unsigned capacity) {
    if(link.socket<0 || !data)return -1;
    link.candidate=false;
    // Read more than the maximum SGPN packet to detect oversized datagrams.
    alignas(16) static unsigned char packet[max_packet];
    for(int attempt=0;attempt<4;++attempt) {
        int length=sizeof packet;
        if(link.adhoc) {
            SceUShort16 port=0;
            const int ret=sceNetAdhocPdpRecv(link.socket,&link.from.mac,&port,packet,&length,0,
                                              SCE_NET_ADHOC_F_NONBLOCK);
            if(unsigned(ret)==SCE_ERROR_NET_ADHOC_WOULD_BLOCK)return 0;
            if(ret<0)return fail("AD HOC RECV",ret);
            if(port!=link.port || !std::memcmp(link.local.data,link.from.mac.data,sizeof link.local.data))continue;
        } else {
            unsigned size=sizeof link.from.ip;
            length=sceNetRecvfrom(link.socket,packet,sizeof packet,SCE_NET_MSG_DONTWAIT,
                                 reinterpret_cast<SceNetSockaddr *>(&link.from.ip),&size);
            if(length<0)return transient(length)?0:fail("UDP RECV",length);
            if(size!=sizeof link.from.ip || link.from.ip.sin_family!=SCE_NET_AF_INET)continue;
        }
        if(length<=0 || unsigned(length)>capacity || unsigned(length)>sizeof packet)continue;
        if(link.pinned && !same(link.destination,link.from))continue;
        std::memcpy(data,packet,unsigned(length));
        link.candidate=true;
        return length;
    }
    return 0;
}

bool reply(const void *packet,unsigned bytes) {
    if(!link.host || link.relay || !link.candidate || link.socket<0 ||
       !packet || !bytes || bytes>max_packet)return false;
    // A vanished lobby candidate must not tear down the active race.
    if(link.adhoc)
        return sceNetAdhocPdpSend(link.socket,&link.from.mac,link.port,packet,int(bytes),0,
                                  SCE_NET_ADHOC_F_NONBLOCK)>=0;
    return sceNetSendto(link.socket,packet,bytes,SCE_NET_MSG_DONTWAIT,
        reinterpret_cast<const SceNetSockaddr *>(&link.from.ip),sizeof link.from.ip)==int(bytes);
}

bool matches(unsigned seat) {
    if(!link.candidate || seat>=6)return false;
    if(link.relay || (!link.host && link.pinned))return true;
    return link.peers[seat].used && same(link.peers[seat],link.from);
}

bool accept_peer(unsigned seat) {
    if(!link.candidate || seat>=6)return false;
    if(link.relay || (!link.host && link.pinned))return true;
    if(!link.host && link.adhoc) {
        // Discover by broadcast. Only accept the validated host afterwards.
        link.destination=link.from;
        link.pinned=true;
        return true;
    }
    for(unsigned i=0;i<6;++i)if(matches(i))return i==seat;
    auto &target=link.peers[seat];
    if(target.used)return false;
    target=link.from;
    target.used=true;
    return true;
}

void remove_peer(unsigned slot) {
    if(!link.host || link.relay || !slot || slot>=6)return;
    for(unsigned i=slot;i<5;++i)link.peers[i]=link.peers[i+1];
    link.peers[5]={};
}

void exclude(unsigned inactive_mask) {
    if(link.adhoc || link.relay || !link.host)return;
    for(unsigned i=1;i<6;++i)if(inactive_mask&(1u<<i))link.peers[i].used=false;
}

bool export_routes(Routes &out,unsigned players) {
    if(!link.adhoc || !link.host || link.socket<0 || players<2 || players>6 ||
       (link.players && link.players!=players))return false;
    out={};
    for(unsigned i=0;i<players;++i) {
        const auto &peer=link.peers[i];
        if(i!=link.seat && !peer.used)return false;
        std::memcpy(out.mac[i],i==link.seat?link.local.data:peer.mac.data,6);
    }
    link.players=players;
    return true;
}

bool import_routes(const Routes &in,unsigned players,unsigned local) {
    if(!link.adhoc || link.host || !link.pinned || link.socket<0 ||
       players<2 || players>6 || !local || local>=players)return false;
    if(link.players) {
        // Once locked, even a delayed packet cannot remap an existing seat.
        if(link.players!=players || link.seat!=local)return false;
        for(unsigned i=0;i<players;++i)
            if(std::memcmp(in.mac[i],link.peers[i].mac.data,6))return false;
        return true;
    }
    if(std::memcmp(in.mac[0],link.destination.mac.data,6) || std::memcmp(in.mac[local],link.local.data,6))return false;
    const unsigned char zero[6]{};
    for(unsigned i=0;i<players;++i) {
        if((in.mac[i][0]&1) || !std::memcmp(in.mac[i],zero,6))return false;
        for(unsigned j=0;j<i;++j)if(!std::memcmp(in.mac[i],in.mac[j],6))return false;
    }
    for(unsigned i=0;i<players;++i) {
        std::memcpy(link.peers[i].mac.data,in.mac[i],6);
        link.peers[i].used=true;
    }
    link.seat=local;
    link.players=players;
    return true;
}

bool migrate(unsigned leader,unsigned inactive_mask) {
    if(!link.adhoc || link.socket<0 || leader>=link.players || (inactive_mask>>link.players) ||
       (link.inactive&~inactive_mask) || (inactive_mask&((1u<<leader)|(1u<<link.seat))))return false;
    link.inactive=inactive_mask;
    link.host=leader==link.seat;
    link.pinned=!link.host;
    link.candidate=false;
    if(link.pinned)std::memcpy(link.destination.mac.data,link.peers[leader].mac.data,6);
    return true;
}

unsigned session_id() {
    // Keep the per-process sequence across close(), even if an emulator
    // reuses the same clock, MAC and UDP port on a quick reconnect.
    static unsigned id{};
    if(id) {
        do {id+=0x9e3779b9u;} while(!id);
        return id;
    }
    SceNetEtherAddr mac=link.local;
    unsigned value=sceKernelGetProcessTimeLow();
    if(!link.adhoc && link.socket>=0) {
        sceNetGetMacAddress(&mac,0);
        SceNetSockaddrIn local{};
        unsigned size=sizeof local;
        if(sceNetGetsockname(link.socket,reinterpret_cast<SceNetSockaddr *>(&local),&size)>=0)
            value^=unsigned(local.sin_port)<<16;
    }
    for(auto byte:mac.data)value=(value^byte)*16777619u;
    id=value?value:1;
    return id;
}
}
