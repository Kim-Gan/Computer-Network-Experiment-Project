#pragma once
#include "CallProgress.h"
#include <QString>

namespace lablink {
inline QString callMessage(const CallProgress& progress, int code) {
    // A local action is more specific than the final response to CANCEL/BYE.
    using End = CallProgress::LocalEnd;
    switch (progress.local) {
    case End::Cancel: return "已取消呼叫";
    case End::Decline: return "已拒接来电";
    case End::Timeout: return "30 秒无人接听，已取消呼叫";
    case End::Network: return "与服务器失去连接，通话已结束";
    case End::Hangup: return "通话已结束";
    case End::None: break;
    }
    if (progress.established && code < 300) return "通话已结束";
    if (progress.inbound && !progress.established && code == 487) return "对方已取消呼叫";
    if (progress.unanswered(code)) return "无人接听";
    switch (code) {
    case 403: return "服务器拒绝了本次呼叫";
    case 404: return "未找到分机，请检查号码";
    case 408: return "呼叫超时，未收到应答";
    case 410: return "该分机已停用";
    case 480: return "对方暂时不可用或无人接听";
    case 486: return "对方忙线或已拒接";
    case 487: return "呼叫已取消";
    case 415:
    case 488:
    case 606: return "音视频协商失败，请检查双方支持的格式";
    case 503: return "服务暂时不可用，请稍后重试";
    case 504: return "服务器响应超时";
    case 600: return "对方忙线";
    case 603: return "对方已拒绝";
    default:
        return code >= 300 ? QString("呼叫失败（SIP %1）").arg(code) :
            progress.inbound ? QStringLiteral("未接来电") : QStringLiteral("呼叫未接通");
    }
}
}
