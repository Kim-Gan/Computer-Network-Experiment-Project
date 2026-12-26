#pragma once
#include "CameraState.h"
#include <pjsua2.hpp>
#include <pj/guid.h>

namespace lablink {
// An out-of-dialog MESSAGE has no call context. Challenge the peer first.
// Only a packet addressed to this call's fresh token may change the display.
class CameraRelay {
    std::string token, remote, reply;
    std::string number, uri;
    int account = PJSUA_INVALID_ID;
    static std::string extension(const std::string& from) {
        auto start = from.rfind('<');
        start = start == std::string::npos ? 0 : start+1;
        if (from.compare(start,4,"sip:")==0) start+=4;
        else if (from.compare(start,5,"sips:")==0) start+=5;
        auto end = from.find('@',start);
        auto id = from.substr(start,end-start);
        return id.size()<=16 && id.find_first_not_of("0123456789")==std::string::npos ? id : "";
    }
    void send(std::string body) {
        pj_str_t to = pj_str(const_cast<char*>(uri.c_str()));
        pj_str_t text = pj_str(const_cast<char*>(body.c_str()));
        auto status = pjsua_im_send(account,&to,nullptr,&text,nullptr,nullptr);
        if (status != PJ_SUCCESS) PJ_LOG(3,("CameraRelay","MESSAGE failed: %d",status));
    }
public:
    void configure(int id,const std::string& peer,const std::string& host) {
        number = extension(peer);
        if (number.empty()) return;
        uri = "sip:"+number+"@"+host;
        account = id;
        char buf[PJ_GUID_MAX_LENGTH];
        pj_str_t guid{buf,0};
        pj_generate_unique_string(&guid);
        token.assign(guid.ptr,guid.slen);
    }
    void receive(CameraState& state,const std::string& from,const std::string& body) {
        const std::string prefix = "LabLink-Camera/2 ";
        if (token.empty() || body.size()>160 || body.compare(0,prefix.size(),prefix) ||
            extension(from)!=number) return;
        auto split = body.find(' ',prefix.size());
        if (split==std::string::npos) return;
        auto source = body.substr(prefix.size(),split-prefix.size());
        if (source.empty() || source.size()>PJ_GUID_MAX_LENGTH ||
            source.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-")!=std::string::npos) return;
        auto data = body.substr(split+1);
        if (data=="?") {
            reply = prefix+token+" "+source+" ready";
            return;
        }
        if (data.compare(0,token.size()+1,token+" ") || (!remote.empty() && source!=remote)) return;
        data.erase(0,token.size()+1);
        if (remote.empty()) {
            remote = source;
            state.retryNow();
        }
        if (data!="ready") state.receive(data);
    }
    void poll(const std::string& packet,bool retry) {
        if (token.empty()) return;
        if (!reply.empty()) { send(reply); reply.clear(); }
        if (packet.empty()) return;
        if (!remote.empty()) send("LabLink-Camera/2 "+token+" "+remote+" "+packet);
        else if (retry) send("LabLink-Camera/2 "+token+" ?");
    }
};
}
