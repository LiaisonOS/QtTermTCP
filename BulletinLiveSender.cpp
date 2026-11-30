/*
 * BulletinLiveSender.cpp
 *
 * Author : Sylvain Deguire (VA2OPS)
 */

#include "BulletinLiveSender.h"
#include "Node2Window.h"

#include <QTimer>
#include <QDateTime>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <QFile>

// Implemented in QtTermTCP.cpp — write to / echo on the active session. We only
// need the pointer, so a forward declaration of the session type is enough.
extern "C" int  SessionWrite(Ui_ListenSession *Sess, char *Buffer, int len);
extern "C" void WritetoOutputWindow(Ui_ListenSession *Sess, unsigned char *Buffer, int Len);

// BBS protocol prompts — kept in sync with BulletinSender.cpp (the headless
// path), verified against BPQ-6.0.25's phrasing. State-specific matches, not a
// generic terminator, because the body prompt ends in ')'.
static const QRegularExpression LIVE_TITLE_RE(
    "Enter\\s+Title", QRegularExpression::CaseInsensitiveOption);
static const QRegularExpression LIVE_BODY_RE(
    "Enter\\s+Message\\s+Text", QRegularExpression::CaseInsensitiveOption);
static const QRegularExpression LIVE_BID_RE(
    "\\bBid:\\s*(\\S+)", QRegularExpression::CaseInsensitiveOption);
static const QRegularExpression LIVE_MSGNUM_RE(
    "\\bMessage:\\s*(\\d+)", QRegularExpression::CaseInsensitiveOption);
static const QRegularExpression LIVE_ERROR_RE(
    "\\b(ERROR|Invalid|Cannot|Rejected|Unable)\\b",
    QRegularExpression::CaseInsensitiveOption);

BulletinLiveSender *g_bulletinLive = nullptr;


BulletinLiveSender::BulletinLiveSender(QObject *parent)
    : QObject(parent)
{
}


bool BulletinLiveSender::start(const Bulletin &b, Ui_ListenSession *sess,
                               bool telnet, int timeoutMin)
{
    if (m_state != Idle) return false;          // one send at a time
    if (!sess)           return false;

    m_bulletin = b;
    m_sess     = sess;
    m_eol      = telnet ? "\r\n" : "\r";        // CRLF telnet, bare CR on air
    m_buf.clear();
    m_bid.clear();
    m_msgNum.clear();

    if (!m_timeout) {
        m_timeout = new QTimer(this);
        m_timeout->setSingleShot(true);
        connect(m_timeout, &QTimer::timeout, this, &BulletinLiveSender::onTimeout);
    }
    m_timeout->start(qMax(1, timeoutMin) * 60 * 1000);

    sendHeader();
    return true;
}


void BulletinLiveSender::sendHeader()
{
    // The operator is already connected to the BBS and sitting at its '>'
    // prompt, so we go straight to the post command. SP = personal message,
    // SB = bulletin. No '@ route' in v1 — you are posting to the BBS you are
    // already on.
    QByteArray cmd = (m_bulletin.type == "P") ? "SP " : "SB ";
    cmd += m_bulletin.to.toUtf8();
    cmd += m_eol;                               // CRLF telnet / bare CR on air
    m_state = WaitingTitlePrompt;
    writeToBbs(cmd);
}


void BulletinLiveSender::writeToBbs(const QByteArray &payload)
{
    if (!m_sess) return;
    QByteArray p = payload;                     // mutable copy for the C APIs
    SessionWrite(m_sess, p.data(), p.size());   // any transport (telnet or RF)
    // Local echo — BPQ telnet does not echo typed lines (the interactive path
    // echoes them too), so mirror what we sent into the terminal view.
    if (!(g_node2 && g_node2->hidesTerminal(m_sess)))   // Node 2.0 "No terminal"
        WritetoOutputWindow(m_sess, reinterpret_cast<unsigned char *>(p.data()), p.size());
}


void BulletinLiveSender::feedInbound(Ui_ListenSession *sess, const char *data, int len)
{
    if (m_state == Idle || sess != m_sess) return;
    m_buf.append(data, len);
    process(QString::fromUtf8(m_buf));
}


void BulletinLiveSender::process(const QString &text)
{
    // A rejection at any pre-BID step is fatal (bad category, not at the BBS
    // prompt, …) — fail fast with the reason instead of waiting for timeout.
    if (m_state != WaitingForBid && LIVE_ERROR_RE.match(text).hasMatch()) {
        finishFail("BBS rejected: " + text.trimmed().right(160));
        return;
    }

    switch (m_state) {
    case WaitingTitlePrompt:
        if (LIVE_TITLE_RE.match(text).hasMatch()) {
            m_state = WaitingBodyPrompt;
            writeToBbs(m_bulletin.title.toUtf8() + m_eol);
            m_buf.clear();                       // so the keyword can't re-fire
        }
        break;

    case WaitingBodyPrompt:
        if (LIVE_BODY_RE.match(text).hasMatch()) {
            m_state = WaitingForBid;
            QString body = m_bulletin.body;
            if (!body.endsWith('\n')) body.append('\n');
            QByteArray eol = m_eol;              // CRLF telnet / bare CR on air
            QByteArray out = body.toUtf8();
            out.replace("\n", eol);              // every body line gets the EOL
            out += "/ex";                        // end-of-message marker
            out += eol;                          // ...on its own line
            writeToBbs(out);
            m_buf.clear();
        }
        break;

    case WaitingForBid: {
        auto bid = LIVE_BID_RE.match(text);
        if (bid.hasMatch()) {
            m_bid = bid.captured(1);
            auto mnum = LIVE_MSGNUM_RE.match(text);
            if (mnum.hasMatch()) m_msgNum = mnum.captured(1);
            finishOk(m_bid, m_msgNum);
        } else if (LIVE_ERROR_RE.match(text).hasMatch()) {
            finishFail("BBS rejected after body: " + text.trimmed().right(160));
        }
        break;
    }

    default:
        break;
    }
}


void BulletinLiveSender::finishOk(const QString &bid, const QString &msgNum)
{
    if (m_timeout) m_timeout->stop();

    // Record the send on the bulletin's pending/ metadata, exactly like the
    // headless BulletinSender: files stay in pending/, the JSON is updated in
    // place with last_sent_* + send_count so the daemon's MD5 reconcile can
    // tell "already sent, unchanged" from "edited since".
    Bulletin b;
    QString err;
    if (BulletinStore::load(m_bulletin.id, "pending", &b, &err)) {
        QString md5;
        QFile body(BulletinStore::pendingDir() + "/" + b.id + ".txt");
        if (body.open(QIODevice::ReadOnly)) {
            QCryptographicHash h(QCryptographicHash::Md5);
            h.addData(body.readAll());
            md5 = QString::fromLatin1(h.result().toHex());
        }
        b.status        = "sent";
        b.bid           = bid;
        b.messageNumber = msgNum;
        b.sentAt        = QDateTime::currentDateTime();
        b.lastSentBid   = bid;
        b.lastSentAt    = b.sentAt.toString(Qt::ISODate);
        b.lastSentMd5   = md5;
        b.sendCount     = b.sendCount + 1;
        BulletinStore::save(b, &err);
    }

    QString detail = "BID: " + bid;
    if (!msgNum.isEmpty()) detail += " (msg " + msgNum + ")";

    reset();
    emit finished(true, detail);
}


void BulletinLiveSender::finishFail(const QString &reason)
{
    if (m_timeout) m_timeout->stop();
    reset();
    emit finished(false, reason);
}


void BulletinLiveSender::onTimeout()
{
    if (m_state == Idle) return;
    QString where;
    switch (m_state) {
    case WaitingTitlePrompt: where = "no Title prompt — are you at the BBS '>' prompt?"; break;
    case WaitingBodyPrompt:  where = "no message-text prompt"; break;
    case WaitingForBid:      where = "message sent, but no BID confirmation"; break;
    default:                 where = "timed out"; break;
    }
    finishFail("Timeout: " + where);
}


void BulletinLiveSender::reset()
{
    m_state = Idle;
    m_sess  = nullptr;
    m_buf.clear();
}
