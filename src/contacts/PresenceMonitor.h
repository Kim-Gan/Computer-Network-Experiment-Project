#pragma once
#include "Presence.h"
#include <pjsua2.hpp>
#include <QStringList>
#include <QRegularExpression>
#include <memory>
#include <vector>

namespace lablink {
// Owned by the login session. Read PJSIP's NOTIFY cache on the SIP event thread.
class PresenceMonitor {
    struct Entry {
        QString number;
        std::unique_ptr<pj::Buddy> presence, dialog;
        Presence last = Presence::Unknown;
    };
    std::vector<Entry> entries;

    static std::unique_ptr<pj::Buddy> subscribe(pj::Account& account, const QString& uri, bool dialog) {
        if (pjsua_get_buddy_count()>=PJSUA_MAX_BUDDIES) return {};
        pj::BuddyConfig config{};
        config.uri = uri.toStdString();
        config.subscribe = !dialog;
        config.subscribe_dlg_event = dialog;
        auto buddy = std::make_unique<pj::Buddy>();
        try { buddy->create(account,config); }
        catch (const pj::Error&) { return {}; }
        return buddy;
    }

    static Presence current(const Entry& entry) {
        if (entry.dialog) {
            pjsua_buddy_dlg_event_info info{};
            if (pjsua_buddy_get_dlg_event_info(entry.dialog->getId(),&info)==PJ_SUCCESS &&
                info.sub_state==PJSIP_EVSUB_STATE_ACTIVE && info.dialog_state.slen>0 &&
                activeDialog(QString::fromUtf8(info.dialog_state.ptr,info.dialog_state.slen)))
                return Presence::Busy;
        }
        if (entry.presence) {
            try {
                auto info = entry.presence->getInfo();
                if (info.subState==PJSIP_EVSUB_STATE_ACTIVE) {
                    const auto& p = info.presStatus;
                    if (p.status==PJSUA_BUDDY_STATUS_OFFLINE) return Presence::Offline;
                    if (p.status==PJSUA_BUDDY_STATUS_ONLINE) {
                        static const QRegularExpression busy(
                            R"(\b(busy|on[ -]the[ -]phone|in[ -]a[ -]call|talking|ringing|do not disturb|dnd)\b|忙碌|通话中)",
                            QRegularExpression::CaseInsensitiveOption);
                        return p.activity==PJRPID_ACTIVITY_BUSY || QString::fromStdString(p.note).contains(busy)
                            ? Presence::Busy : Presence::Online;
                    }
                }
            } catch (const pj::Error&) {}
        }
        return Presence::Unknown;
    }
public:
    static bool activeDialog(QString state) {
        state = state.trimmed().toLower();
        return state=="confirmed" || state=="early" || state=="trying" || state=="proceeding";
    }
    void clear() { entries.clear(); }
    void start(pj::Account& account, const QString& host, const QString& self, const QStringList& numbers) {
        clear();
        static const QRegularExpression valid("^[0-9]{1,16}$");
        auto unique = numbers;
        unique.removeDuplicates();
        for (const auto& n : unique) {
            if (n==self || !valid.match(n).hasMatch()) continue;
            const auto uri = "sip:"+n+"@"+host;
            entries.push_back({n,subscribe(account,uri,false),nullptr});
        }
        // PJSIP allows only one event package per Buddy. Prioritize presence.
        for (auto& e : entries)
            e.dialog = subscribe(account,"sip:"+e.number+"@"+host,true);
    }
    template<class Update> void refresh(Update update) {
        for (auto& e : entries) {
            auto state = current(e);
            if (state!=e.last) {
                e.last = state;
                update(e.number,state);
            }
        }
    }
};
}
