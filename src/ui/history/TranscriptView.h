#pragma once
#include <QTextBrowser>
#include <QScrollBar>
#include <QJsonObject>
#include <QJsonArray>
#include <algorithm>
#include <array>
#include <vector>

class TranscriptView final : public QTextBrowser {
    struct Entry { qint64 ms; int begin, end; };
    struct Span { qint64 ms, stop; };
    struct Track {
        std::vector<Entry> entries;
        std::vector<Span> spans;
        template<class T>
        static const T* latest(const std::vector<T>& rows,qint64 ms) {
            auto next=std::upper_bound(rows.begin(),rows.end(),ms,
                [](qint64 t,const T& row){ return t < row.ms; });
            return next==rows.begin() ? nullptr : &*std::prev(next);
        }
        const Entry* current(qint64 ms,bool timed) const {
            if (timed) {
                const auto* span=latest(spans,ms);
                if (!span || ms>=span->stop) return nullptr;
            }
            return latest(entries,ms);
        }
    };
    std::array<Track,2> tracks;
    std::array<const Entry*,2> active{};
    bool timed=false;
public:
    void resetTranscript() {
        active={};
        setExtraSelections({});
        tracks={};
        timed=false;
        clear();
    }
    void setSpans(const QJsonObject& obj) {
        for (int i=0;i<2;++i) {
            auto value=obj.value(i==0 ? "我" : "对方");
            if (!value.isArray()) return;
            auto& spans=tracks[i].spans;
            for (const auto& row:value.toArray()) {
                auto pair=row.toArray();
                if (pair.size()!=2) return;
                const auto start=pair.at(0).toInteger(-1), stop=pair.at(1).toInteger(-1);
                if (start<0 || stop<=start || (!spans.empty() && start<spans.back().ms)) return;
                if (!spans.empty() && start<=spans.back().stop)
                    spans.back().stop=std::max(spans.back().stop,stop);
                else spans.push_back({start,stop});
            }
        }
        timed=true;
    }
    void addSpeech(qint64 ms,int begin,int end,bool mine) {
        // Old transcripts share one timeline because they have no end times.
        tracks[timed && !mine ? 1 : 0].entries.push_back({ms,begin,end});
    }
    void finishTranscript() {
        for (auto& track:tracks) {
            std::stable_sort(track.entries.begin(),track.entries.end(),
                [](const Entry& a,const Entry& b){ return a.ms < b.ms; });
            // Mirror sense_rows' 1.4 s grouping window, but never bridge
            // different paragraphs or speakers. Keep raw VAD data unchanged.
            constexpr qint64 maxGapMs=1400;
            for (size_t i=1;i<track.spans.size();++i) {
                auto& previous=track.spans[i-1];
                const auto& next=track.spans[i];
                if (next.ms-previous.stop>maxGapMs) continue;
                const auto* before=Track::latest(track.entries,previous.stop-1);
                if (before && before==Track::latest(track.entries,next.ms))
                    previous.stop=next.ms;
            }
        }
    }
    void highlightAt(qint64 ms) {
        std::array<const Entry*,2> next{tracks[0].current(ms,timed),tracks[1].current(ms,timed)};
        if (next==active) return;
        active=next;
        QList<QTextEdit::ExtraSelection> ranges;
        for (int i=0;i<2;++i) {
            const auto* entry=active[i];
            if (!entry) continue;
            QTextEdit::ExtraSelection selection;
            selection.cursor=QTextCursor(document());
            selection.cursor.setPosition(entry->begin);
            selection.cursor.setPosition(entry->end,QTextCursor::KeepAnchor);
            selection.format.setBackground(QColor(timed && i==0 ? "#d9f5ee" : "#e2eeff"));
            ranges.append(selection);
        }
        setExtraSelections(ranges);
        if (ranges.isEmpty() || textCursor().hasSelection()) return;
        // Keep both speakers in view when they fit. Otherwise follow the newer one.
        int first=document()->characterCount(), last=0, newest=0;
        for (const auto* entry:active) {
            if (!entry) continue;
            first=std::min(first,entry->begin);
            newest=std::max(newest,entry->begin);
            last=std::max(last,entry->end);
        }
        QTextCursor cursor(document());
        cursor.setPosition(first);
        int top=cursorRect(cursor).top();
        cursor.setPosition(last);
        const int bottom=cursorRect(cursor).bottom();
        const int height=viewport()->height();
        if (bottom-top>=height) {
            cursor.setPosition(newest);
            top=cursorRect(cursor).top();
        }
        if (top<0 || bottom>=height) {
            auto* bar=verticalScrollBar();
            bar->setValue(bar->value()+top-std::min(height/5,std::max(0,height-(bottom-top)-1)));
        }
    }
};
