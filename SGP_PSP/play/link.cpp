#include "link.hpp"
#include <pspkernel.h>
#include <psputility_modules.h>
#include <pspnet.h>
#include <pspnet_adhoc.h>
#include <pspnet_adhocctl.h>
#include <pspnet_apctl.h>
#include <pspnet_inet.h>
#include <netinet/in.h>
#include <cstdio>
#include <cstring>

namespace sgplink {
namespace {
constexpr unsigned pdp_would_block=0x80410709;
constexpr unsigned pdp_invalid_addr=0x80410702, pdp_not_connected=0x8041070b;
constexpr unsigned pdp_disconnected=0x8041070c, pdp_no_entry=0x80410716;
constexpr unsigned max_packet=2048;
constexpr char group[]="STUNTGP";

struct Link {
    bool adhoc{},common{},module{},net{},stack{},control{},connecting{};
    bool pinned{},candidate{},relay{},host{};
    unsigned players{},seat{},inactive{};
    unsigned started{};
    unsigned short port{};
    int socket=-1;
    productStruct product{};
    unsigned char local[8]{},peer[8]{},last[8]{};
    sockaddr_in destination{},from{};
    struct Endpoint {
        unsigned char mac[6]{};
        sockaddr_in ip{};
        bool used{};
    } endpoint[6]{};
    int module_id() const { return adhoc?PSP_MODULE_NET_ADHOC:PSP_MODULE_NET_INET; }
} link;
char message[64]="OFFLINE";

int fail(const char *what,int code=0) {
    if(code)std::snprintf(message,sizeof message,"%s %08X",what,unsigned(code));
    else std::snprintf(message,sizeof message,"%s",what);
    close();
    return -1;
}

bool load(int id,bool &owned) {
    const int err=sceUtilityLoadModule(id);
    owned=err>=0;
    if(owned || unsigned(err)==SCE_ERROR_MODULE_ALREADY_LOADED)return true;
    fail("NET MODULE",err);
    return false;
}

// Strict decimal octets. No DNS, octal interpretation or blocking resolver.
bool address(const char *ip,sockaddr_in &out,unsigned short port) {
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
    out.sin_family=AF_INET;
    out.sin_port=htons(port);
    out.sin_addr.s_addr=htonl(value);
    return true;
}

int udp_socket() {
    link.socket=sceNetInetSocket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(link.socket<0)return fail("UDP SOCKET",sceNetInetGetErrno());
    const int on=1;
    if(sceNetInetSetsockopt(link.socket,SOL_SOCKET,SO_NONBLOCK,&on,sizeof on)<0)
        return fail("UDP NONBLOCK",sceNetInetGetErrno());
    // Only the direct host needs a known local port. An ephemeral source
    // port lets both clients of a relay use the same network or machine.
    sockaddr_in local{};
    local.sin_len=sizeof local;
    local.sin_family=AF_INET;
    local.sin_port=link.pinned?0:htons(link.port);
    local.sin_addr.s_addr=INADDR_ANY;
    if(sceNetInetBind(link.socket,reinterpret_cast<sockaddr *>(&local),sizeof local)<0)
        return fail("UDP BIND",sceNetInetGetErrno());
    SceNetApctlInfo info{};
    if(sceNetApctlGetInfo(PSP_NET_APCTL_INFO_IP,&info)<0)info.ip[0]=0;
    if(link.pinned)std::snprintf(message,sizeof message,"WIFI %.15s",info.ip);
    else std::snprintf(message,sizeof message,"HOST %.15s PORT %u",info.ip,unsigned(link.port));
    return 1;
}

// sceNetInetGetErrno uses the firmware's socket error numbers. A late
// ICMP port-unreachable can arrive while a direct host is still starting.
bool transient(int error) {
    return error==11 || error==35 || error==54 || error==61 || error==111;
}
}

const char *status() {return message;}

void close() {
    if(link.adhoc) {
        if(link.socket>=0)sceNetAdhocPdpDelete(link.socket,0);
        if(link.connecting)sceNetAdhocctlDisconnect();
        if(link.control)sceNetAdhocctlTerm();
        if(link.stack)sceNetAdhocTerm();
    } else {
        if(link.socket>=0)sceNetInetClose(link.socket);
        if(link.connecting)sceNetApctlDisconnect();
        if(link.control)sceNetApctlTerm();
        if(link.stack)sceNetInetTerm();
    }
    if(link.net)sceNetTerm();
    if(link.module)sceUtilityUnloadModule(link.module_id());
    if(link.common)sceUtilityUnloadModule(PSP_MODULE_NET_COMMON);
    link=Link{};
}

bool open(bool adhoc,bool host,const char *ipv4,unsigned port,unsigned profile,bool relay) {
    close();
    if(!port || port>65535) {fail("INVALID PORT");return false;}
    link.adhoc=adhoc;
    link.host=host;link.relay=relay;
    link.port=static_cast<unsigned short>(port);
    link.pinned=!adhoc && (!host || relay);
    if(link.pinned && !address(ipv4,link.destination,link.port)) {
        fail("CHECK IP ADDRESS");return false;
    }
    if(!load(PSP_MODULE_NET_COMMON,link.common) || !load(link.module_id(),link.module))return false;
    int err=sceNetInit(256*1024,0x20,0x1000,0x20,0x1000);
    if(err<0) {fail("NET INIT",err);return false;}
    link.net=true;
    err=adhoc?sceNetAdhocInit():sceNetInetInit();
    if(err<0) {fail("NET STACK",err);return false;}
    link.stack=true;
    std::memcpy(link.product.product,"SGPP00001",9);
    err=adhoc?sceNetAdhocctlInit(0x2000,0x30,&link.product):sceNetApctlInit(0x8000,0x30);
    if(err<0) {fail("WIFI INIT",err);return false;}
    link.control=true;
    // Connect can form the group if it does not exist. Either station
    // can arrive first. Host/guest roles are agreed at the game layer.
    err=adhoc?sceNetAdhocctlConnect(group):sceNetApctlConnect(int(profile));
    if(err<0) {fail(adhoc?"AD HOC CONNECT":"WIFI PROFILE",err);return false;}
    link.connecting=true;
    link.started=sceKernelGetSystemTimeLow();
    if(adhoc)std::snprintf(message,sizeof message,"JOINING %s",group);
    else std::snprintf(message,sizeof message,"WIFI PROFILE %u",profile);
    return true;
}

int poll() {
    if(!link.connecting)return -1;
    if(link.socket>=0)return 1;
    int state=0;
    const int err=link.adhoc?sceNetAdhocctlGetState(&state):sceNetApctlGetState(&state);
    if(err<0)return fail("WIFI STATE",err);
    if(state!=(link.adhoc?1:PSP_NET_APCTL_STATE_GOT_IP)) {
        if(unsigned(sceKernelGetSystemTimeLow()-link.started)>30000000u)return fail("WIFI TIMEOUT");
        return 0;
    }
    if(!link.adhoc)return udp_socket();
    const int mac=sceNetGetLocalEtherAddr(link.local);
    if(mac<0)return fail("AD HOC ADDRESS",mac);
    link.socket=sceNetAdhocPdpCreate(link.local,link.port,16*1024,0);
    if(link.socket<0)return fail("AD HOC SOCKET",link.socket);
    std::memset(link.peer,0xff,6);
    std::snprintf(message,sizeof message,"AD HOC %s",group);
    return 1;
}

bool send(const void *data,unsigned bytes) {
    if(link.socket<0 || !bytes || bytes>max_packet)return false;
    if(link.adhoc) {
        const auto write=[&](unsigned char *mac) {
            const int ret=sceNetAdhocPdpSend(link.socket,mac,link.port,const_cast<void *>(data),bytes,0,1);
            const unsigned err=unsigned(ret);
            if(ret>=0 || err==pdp_would_block)return true;
            // A station can vanish before the race detects its timeout.
            // Keep the socket and the remaining routes alive in that window.
            if(link.players && (err==pdp_invalid_addr || err==pdp_not_connected ||
                                err==pdp_disconnected || err==pdp_no_entry))return true;
            fail("AD HOC SEND",ret);return false;
        };
        if(!link.host || !link.inactive)return write(link.peer);
        // PPSSPP can lose broadcast delivery when its PRO server exits.
        for(unsigned i=0;i<link.players;++i)
            if(i!=link.seat && !(link.inactive&(1u<<i)) && !write(link.endpoint[i].mac))return false;
        return true;
    }
    const auto write=[&](sockaddr_in &to) {
        const int ret=int(sceNetInetSendto(link.socket,data,bytes,MSG_DONTWAIT,
            reinterpret_cast<sockaddr *>(&to),sizeof to));
        if(ret==int(bytes) || transient(sceNetInetGetErrno()))return true;
        fail("UDP SEND",sceNetInetGetErrno());return false;
    };
    if(link.pinned)return write(link.destination);
    // Direct IPv4 host. A relay or an Ad Hoc broadcast only needs one send.
    for(auto &dest:link.endpoint)if(dest.used && !write(dest.ip))return false;
    return true;
}

int receive(void *data,unsigned capacity) {
    if(link.socket<0)return -1;
    link.candidate=false;
    // Read a full datagram even for a shorter application buffer, so that
    // an oversized datagram cannot masquerade as an exact-size message.
    alignas(16) static unsigned char packet[max_packet];
    for(int attempt=0;attempt<4;++attempt) {
        unsigned length=sizeof packet;
        if(link.adhoc) {
            unsigned short port=0;
            const int ret=sceNetAdhocPdpRecv(link.socket,link.last,&port,packet,&length,0,1);
            if(unsigned(ret)==pdp_would_block)return 0;
            if(ret<0)return fail("AD HOC RECV",ret);
            if(port!=link.port || !std::memcmp(link.local,link.last,6))continue;
            if(link.pinned && std::memcmp(link.peer,link.last,6))continue;
        } else {
            socklen_t size=sizeof link.from;
            const int ret=int(sceNetInetRecvfrom(link.socket,packet,length,MSG_DONTWAIT,
                reinterpret_cast<sockaddr *>(&link.from),&size));
            if(ret<0) {
                const int err=sceNetInetGetErrno();
                if(transient(err))return 0;
                return fail("UDP RECV",err);
            }
            if(size!=sizeof link.from || link.from.sin_family!=AF_INET)continue;
            if(link.pinned && (link.from.sin_port!=link.destination.sin_port ||
                link.from.sin_addr.s_addr!=link.destination.sin_addr.s_addr))continue;
            length=unsigned(ret);
        }
        if(!length || length>capacity || length>sizeof packet)continue;
        std::memcpy(data,packet,length);
        link.candidate=true;
        return int(length);
    }
    return 0;
}

bool reply(const void *packet,unsigned bytes) {
    if(!link.host || link.relay || !link.candidate || link.socket<0 ||
       !packet || !bytes || bytes>max_packet)return false;
    // A vanished lobby candidate must not tear down the active race.
    if(link.adhoc)
        return sceNetAdhocPdpSend(link.socket,link.last,link.port,const_cast<void *>(packet),bytes,0,1)>=0;
    return int(sceNetInetSendto(link.socket,packet,bytes,MSG_DONTWAIT,
        reinterpret_cast<sockaddr *>(&link.from),sizeof link.from))==int(bytes);
}

bool matches(unsigned seat) {
    if(!link.candidate || seat>=6)return false;
    if(link.relay || (!link.host && link.pinned))return true;
    const auto &target=link.endpoint[seat];
    if(!target.used)return false;
    if(link.adhoc)return !std::memcmp(target.mac,link.last,6);
    return link.from.sin_port==target.ip.sin_port &&
           link.from.sin_addr.s_addr==target.ip.sin_addr.s_addr;
}

bool accept_peer(unsigned seat) {
    if(!link.candidate || seat>=6)return false;
    if(link.relay || (!link.host && link.pinned))return true;
    if(!link.host && link.adhoc) {
        // Guests discover by broadcast, then only talk to the host.
        std::memcpy(link.peer,link.last,6);link.pinned=true;return true;
    }
    for(unsigned i=0;i<6;++i)if(matches(i))return i==seat;
    auto &target=link.endpoint[seat];
    if(target.used)return false;
    target.ip=link.from;
    std::memcpy(target.mac,link.last,6);
    target.used=true;
    return true;
}

void remove_peer(unsigned slot) {
    if(!link.host || link.relay || !slot || slot>=6)return;
    for(unsigned i=slot;i<5;++i)link.endpoint[i]=link.endpoint[i+1];
    link.endpoint[5]={};
}

void exclude(unsigned inactive_mask) {
    if(link.adhoc || link.relay || !link.host)return;
    for(unsigned i=1;i<6;++i)if(inactive_mask&(1u<<i))link.endpoint[i].used=false;
}

bool export_routes(Routes &out,unsigned players) {
    if(!link.adhoc || !link.host || link.socket<0 || players<2 || players>6 ||
       (link.players && link.players!=players))return false;
    out={};
    for(unsigned i=0;i<players;++i) {
        const auto &peer=link.endpoint[i];
        if(i!=link.seat && !peer.used)return false;
        std::memcpy(out.mac[i],i==link.seat?link.local:peer.mac,6);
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
            if(std::memcmp(in.mac[i],link.endpoint[i].mac,6))return false;
        return true;
    }
    if(std::memcmp(in.mac[0],link.peer,6) || std::memcmp(in.mac[local],link.local,6))return false;
    const unsigned char zero[6]{};
    for(unsigned i=0;i<players;++i) {
        if((in.mac[i][0]&1) || !std::memcmp(in.mac[i],zero,6))return false;
        for(unsigned j=0;j<i;++j)if(!std::memcmp(in.mac[i],in.mac[j],6))return false;
    }
    for(unsigned i=0;i<players;++i) {
        std::memcpy(link.endpoint[i].mac,in.mac[i],6);
        link.endpoint[i].used=true;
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
    if(link.pinned)std::memcpy(link.peer,link.endpoint[leader].mac,6);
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
    // Simultaneous boots can have identical emulated system times.
    // Mix in the local station address, without putting the MAC in UDP data.
    unsigned char mac[8]{};
    sceNetGetLocalEtherAddr(mac);
    unsigned value=sceKernelGetSystemTimeLow();
    for(unsigned i=0;i<6;++i)value=(value^mac[i])*16777619u;
    id=value?value:1;
    return id;
}
}
