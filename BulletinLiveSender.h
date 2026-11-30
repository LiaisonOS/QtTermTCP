/*
 * BulletinLiveSender.h
 *
 * Posts a BBS bulletin over the operator's ALREADY-OPEN QtTermTCP session,
 * instead of the headless BulletinSender (which opens its own connection).
 *
 * When the active session is a live Telnet link to a BBS and the operator hits
 * "Send" in the composer, we inject the SP/SB -> title -> body -> /ex exchange
 * over the existing clientSocket, watching the inbound BBS text for the title
 * and message-text prompts and the BID, echoing each line into the terminal so
 * the operator watches it happen. The session is left connected afterwards.
 *
 * This is the Telnet-first path. Over-the-air (VARA / Mercury) bulletin sending
 * stays the job of the headless BulletinSender; the composer only offers "Send"
 * when the active session is Telnet.
 *
 * Author : Sylvain Deguire (VA2OPS)
 */

#ifndef BULLETINLIVESENDER_H
#define BULLETINLIVESENDER_H

#include <QObject>
#include <QByteArray>
#include <QString>

#include "Bulletin.h"

class Ui_ListenSession;
class QTimer;

class BulletinLiveSender : public QObject
{
    Q_OBJECT

public:
    explicit BulletinLiveSender(QObject *parent = nullptr);

    // Begin posting `b` over the already-connected session `sess`. The caller
    // must have verified `sess` is a live Telnet session at (or near) the BBS
    // prompt. Returns false if a send is already in progress or `sess` is null.
    // `telnet` selects the line ending: CRLF for Telnet, bare CR on air
    // (VARA / packet), matching what each transport's BBS expects.
    bool start(const Bulletin &b, Ui_ListenSession *sess, bool telnet,
               int timeoutMin = 5);

    // True while a send is mid-flight — the inbound tap feeds us only then.
    bool busy() const { return m_state != Idle; }

    // Called from the receive path for every inbound chunk; we act only on data
    // for our own session while busy.
    void feedInbound(Ui_ListenSession *sess, const char *data, int len);

signals:
    // ok=true  -> detail is a human receipt ("BID: ... (msg N)")
    // ok=false -> detail is the failure reason
    void finished(bool ok, const QString &detail);

private slots:
    void onTimeout();

private:
    enum State {
        Idle,
        WaitingTitlePrompt,
        WaitingBodyPrompt,
        WaitingForBid,
    };

    void sendHeader();
    void process(const QString &textSoFar);
    void writeToBbs(const QByteArray &payload);   // socket + local echo
    void finishOk(const QString &bid, const QString &msgNum);
    void finishFail(const QString &reason);
    void reset();

    State              m_state   = Idle;
    Bulletin           m_bulletin;
    Ui_ListenSession  *m_sess    = nullptr;
    QByteArray         m_buf;
    QByteArray         m_eol = "\r\n";   // line ending (CRLF telnet / CR on air)
    QTimer            *m_timeout = nullptr;
    QString            m_bid;
    QString            m_msgNum;
};

// The single app-wide instance (mirrors g_bbsCache), created by QtTermTCP.
extern BulletinLiveSender *g_bulletinLive;

// Implemented in QtTermTCP.cpp, where the session globals live. Let the
// composer / outbox query connection type and fire a live send without pulling
// in the whole QtTermTCP header.
bool liveSessionIsTelnet();           // active session is a connected Telnet link
bool liveSessionConnected();          // active session connected on ANY transport
bool liveBulletinSend(const Bulletin &b);  // false if not connected / already busy

#endif
