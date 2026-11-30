#include "BBSCache.h"
#include <QDir>
#include <QStandardPaths>
#include <QSqlQuery>
#include <QSqlError>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QTextStream>

static QFile g_logFile;

static void bbsLog(const QString &msg)
{
    if (!g_logFile.isOpen()) return;
    QTextStream out(&g_logFile);
    out << QDateTime::currentDateTime().toString("hh:mm:ss.zzz") << " " << msg << "\n";
    g_logFile.flush();
}

// Global pointer — set in QtTermTCP constructor
BBSCache *g_bbsCache = nullptr;

BBSCache::BBSCache(QObject *parent)
    : QObject(parent)
{
    // Compile regex patterns once
    m_rxBanner1 = QRegularExpression("Connected to BBS");
    m_rxBanner2 = QRegularExpression("\\*+ Connected to (\\S+)");
    m_rxBPQVersion = QRegularExpression("\\[BPQ-([^\\]]+)\\]");
    m_rxPrompt = QRegularExpression("de ([A-Z0-9/\\-]+)>");
    m_rxListLine = QRegularExpression(
        "^\\s*(\\d+)\\s+"              // msg_id
        "(\\d{1,2}-\\w{3})\\s+"        // date (e.g. 18-Apr)
        "([A-Z][\\$FNKPYD])\\s+"      // type (e.g. BN, B$, BF, BK, PN, PY)
        "(\\d+)\\s+"                   // size
        "(\\S+)\\s+"                   // category (e.g. WX, NEWS, ALL)
        "(?:@(\\S+)\\s+)?"             // distribution (e.g. ON, USA, WW) - none on local personal mail
        "(\\S+)\\s+"                   // from callsign
        "(.+)$"                        // title (rest of line)
    );
    m_rxMsgEnd = QRegularExpression("\\[End of Message #(\\d+) from (\\S+)\\]");

    initDb();
}

BBSCache::~BBSCache()
{
    if (m_db.isOpen())
        m_db.close();
}

// ============================================================================
// Database
// ============================================================================

void BBSCache::initDb()
{
    // Create cache directory
    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                       + "/QtTermTCP/bbs-cache";
    QDir().mkpath(cacheDir);

    QString dbPath = cacheDir + "/bbscache.db";

    // Open log file
    g_logFile.setFileName(cacheDir + "/bbscache.log");
    g_logFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
    bbsLog("BBSCache: started");

    m_db = QSqlDatabase::addDatabase("QSQLITE", "bbscache");
    m_db.setDatabaseName(dbPath);

    if (!m_db.open()) {
        qWarning() << "BBSCache: Failed to open database:" << m_db.lastError().text();
        return;
    }

    QSqlQuery q(m_db);

    q.exec("CREATE TABLE IF NOT EXISTS nodes ("
           "id INTEGER PRIMARY KEY AUTOINCREMENT,"
           "callsign TEXT UNIQUE NOT NULL,"
           "last_connected INTEGER"
           ")");

    q.exec("CREATE TABLE IF NOT EXISTS sessions ("
           "id INTEGER PRIMARY KEY AUTOINCREMENT,"
           "node_id INTEGER REFERENCES nodes(id),"
           "started INTEGER NOT NULL,"
           "ended INTEGER,"
           "raw_text TEXT"
           ")");

    q.exec("CREATE TABLE IF NOT EXISTS bulletins ("
           "id INTEGER PRIMARY KEY AUTOINCREMENT,"
           "node_id INTEGER REFERENCES nodes(id),"
           "msg_id INTEGER NOT NULL,"
           "date TEXT,"
           "type TEXT,"
           "size INTEGER,"
           "category TEXT,"
           "dist TEXT,"
           "from_call TEXT,"
           "title TEXT,"
           "body TEXT,"
           "cached_at INTEGER,"
           "UNIQUE(node_id, msg_id)"
           ")");

    // Cached "?" command output — one blob per node, replaced on each capture
    // so the operator doesn't have to re-ask the (often long) help every time.
    q.exec("CREATE TABLE IF NOT EXISTS node_help ("
           "node_id INTEGER PRIMARY KEY REFERENCES nodes(id),"
           "help_text TEXT,"
           "updated INTEGER"
           ")");
}

int BBSCache::getOrCreateNode(const QString &callsign)
{
    QSqlQuery q(m_db);
    q.prepare("SELECT id FROM nodes WHERE callsign = ?");
    q.addBindValue(callsign);
    if (!q.exec()) {
        qWarning() << "BBSCache getOrCreateNode SELECT failed:" << q.lastError().text();
        return -1;
    }

    if (q.next()) {
        int id = q.value(0).toInt();
        return id;
    }

    q.prepare("INSERT INTO nodes (callsign, last_connected) VALUES (?, ?)");
    q.addBindValue(callsign);
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    if (!q.exec()) {
        qWarning() << "BBSCache getOrCreateNode INSERT failed:" << q.lastError().text();
        return -1;
    }

    int id = q.lastInsertId().toInt();
    return id;
}

void BBSCache::storeBulletin(int nodeId, const QVariantMap &b)
{
    QSqlQuery q(m_db);
    // INSERT OR IGNORE (not REPLACE): a re-list (LL 50 after LL 25) must NOT
    // overwrite an existing bulletin row — that would wipe the cached body the
    // operator already read (losing its green/cached state). Bulletins are
    // immutable (a given msg# never changes), so keeping the existing row is
    // correct; only genuinely new message numbers get inserted.
    q.prepare("INSERT OR IGNORE INTO bulletins "
              "(node_id, msg_id, date, type, size, category, dist, from_call, title, cached_at) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(nodeId);
    q.addBindValue(b["msg_id"]);
    q.addBindValue(b["date"]);
    q.addBindValue(b["type"]);
    q.addBindValue(b["size"]);
    q.addBindValue(b["category"]);
    q.addBindValue(b["dist"]);
    q.addBindValue(b["from_call"]);
    q.addBindValue(b["title"]);
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    if (!q.exec())
        qWarning() << "BBSCache storeBulletin failed:" << q.lastError().text()
                   << "node_id=" << nodeId << "msg_id=" << b["msg_id"];
}

void BBSCache::storeMessageBody(int nodeId, int msgId, const QString &body)
{
    QSqlQuery q(m_db);
    q.prepare("UPDATE bulletins SET body = ? WHERE node_id = ? AND msg_id = ?");
    q.addBindValue(body);
    q.addBindValue(nodeId);
    q.addBindValue(msgId);
    q.exec();
}

// ============================================================================
// Hook points — called from existing code
// ============================================================================

void BBSCache::onDataReceived(Ui_ListenSession *sess, const char *data, int len)
{
    if (!m_db.isOpen())
        return;

    // Get or create session state
    SessionState &st = m_sessions[sess];

    // Strip control characters and Telnet IAC bytes before buffering.
    // The raw buffer may contain 0xFF IAC sequences, 0xFE monitor markers,
    // NUL keepalives, and other non-printable bytes that corrupt regex matching.
    // Keep only printable ASCII plus \r and \n.
    QByteArray clean;
    clean.reserve(len);
    const unsigned char *src = reinterpret_cast<const unsigned char *>(data);
    bool skipIAC = false;
    for (int i = 0; i < len; i++) {
        unsigned char c = src[i];
        if (c == 0xFF) {            // Telnet IAC — skip this byte and the next two
            skipIAC = true;
            continue;
        }
        if (skipIAC) {
            if (c >= 0xFB && c <= 0xFE) continue;  // IAC option command byte
            skipIAC = false;                         // IAC + data byte consumed
            continue;
        }
        // Keep CR/LF, printable ASCII, and all high bytes (>= 0x80) — the
        // latter are the UTF-8 bytes of accented characters (é è à ç É …).
        // Dropping them (the old < 0x7F test) deleted the whole letter.
        if (c == '\r' || c == '\n' || (c >= 0x20 && c != 0x7F))
            clean.append((char)c);
    }

    // Append raw bytes; decode UTF-8 per complete line below so a multi-byte
    // character is never split across TCP chunks.
    st.lineBuffer.append(clean);

    // Process complete lines
    int pos;
    while ((pos = st.lineBuffer.indexOf('\r')) != -1) {
        if (st.state == ReadingFile) {
            // A file being read: keep its blank lines and indentation.
            QString raw = QString::fromUtf8(st.lineBuffer.left(pos));
            st.lineBuffer.remove(0, pos + 1);
            if (!st.lineBuffer.isEmpty() && st.lineBuffer[0] == '\n')
                st.lineBuffer.remove(0, 1);
            while (raw.startsWith('\n')) raw.remove(0, 1);
            while (!raw.isEmpty() && raw.at(raw.size() - 1).isSpace()) raw.chop(1);
            processLine(sess, raw);
            continue;
        }
        QString line = QString::fromUtf8(st.lineBuffer.left(pos)).trimmed();
        st.lineBuffer.remove(0, pos + 1);

        // Skip empty lines
        if (line.isEmpty())
            continue;

        // Also strip \n if present at start after \r
        if (!st.lineBuffer.isEmpty() && st.lineBuffer[0] == '\n')
            st.lineBuffer.remove(0, 1);

        processLine(sess, line);
    }

    // Also check for \n without \r
    while ((pos = st.lineBuffer.indexOf('\n')) != -1) {
        QString line = QString::fromUtf8(st.lineBuffer.left(pos)).trimmed();
        st.lineBuffer.remove(0, pos + 1);

        if (line.isEmpty())
            continue;

        processLine(sess, line);
    }

    // Handle unterminated prompt: if the buffer contains only a prompt pattern
    // (e.g. ">" or "de CALL>") with no line terminator, process it immediately.
    // BBS nodes often send the prompt without \r\n.
    {
        QString pending = QString::fromUtf8(st.lineBuffer).trimmed();
        if (!pending.isEmpty() && detectPrompt(pending)) {
            st.lineBuffer.clear();
            processLine(sess, pending);
        }
    }
}

void BBSCache::beginQuiet(Ui_ListenSession *sess)
{
    if (!sess) return;
    SessionState &st = m_sessions[sess];
    st.quiet = true;
    st.quietSince = QDateTime::currentMSecsSinceEpoch();
}

bool BBSCache::isQuiet(Ui_ListenSession *sess)
{
    if (!sess || !m_sessions.contains(sess)) return false;
    SessionState &st = m_sessions[sess];
    if (st.quiet && QDateTime::currentMSecsSinceEpoch() - st.quietSince > 120000)
        st.quiet = false;                 // the prompt never came: show again
    return st.quiet;
}

void BBSCache::onCommandSent(Ui_ListenSession *sess, const QString &cmd)
{
    if (!m_db.isOpen())
        return;

    SessionState &st = m_sessions[sess];
    st.quiet = false;                     // a new command ends any quiet reply
    QString trimmed = cmd.trimmed().toUpper();

    if (st.state == AtPrompt) {
        if (trimmed.startsWith("LL") || trimmed.startsWith("L ") ||
            trimmed == "L" || trimmed.startsWith("LM") ||
            trimmed.startsWith("LB") || trimmed.startsWith("LT") ||
            trimmed.startsWith("LP") || trimmed.startsWith("L>") ||
            trimmed.startsWith("L<") || trimmed.startsWith("L@")) {
            // List command — switch to parsing list
            st.state = ParsingList;
            m_lastList[st.nodeCall].clear();      // this reply's ids, from scratch
        }
        else if (trimmed.startsWith("R ")) {
            // Read command — extract message ID
            bool ok;
            int msgId = trimmed.mid(2).trimmed().toInt(&ok);
            if (ok) {
                st.state = ReadingMessage;
                st.currentMsgId = msgId;
                st.messageAccum.clear();
            }
        }
        else if (trimmed.startsWith("SP ") || trimmed.startsWith("SB ") ||
                 trimmed.startsWith("SR ")) {
            // Send Personal / Send Bulletin / Send Reply — composing, ignore incoming
            st.state = ComposingMessage;
        }
        else if (trimmed == "FILES" || trimmed.startsWith("LISTF")) {
            // FILES: "name size" per line until the prompt.
            st.filesAccum.clear();
            st.state = ReadingFiles;
        }
        else if (trimmed.startsWith("READ ") || trimmed.startsWith("READFILE ")) {
            // READ <name>: the file's text until the prompt (name as typed).
            st.fileName = cmd.trimmed().section(' ', 1).trimmed();
            st.fileAccum.clear();
            st.state = ReadingFile;
        }
        else if (trimmed == "?" || trimmed == "H" || trimmed == "HELP") {
            // Help command — capture its (often long) output until the next
            // prompt and cache it per node. Works at the node level and inside
            // the BBS; the latest "?" wins for that node.
            st.helpAccum.clear();
            st.state = ReadingHelp;
        }
    }
}

// ============================================================================
// Line processing — state machine
// ============================================================================

// Base callsign (SSID stripped, upper-cased) for comparing node identity, so
// "VA2OPS" (from a prompt) and "VA2OPS-7" (from a banner) count as the same
// station and don't create a duplicate or a false node-switch.
static QString baseCall(const QString &call)
{
    return call.section('-', 0, 0).trimmed().toUpper();
}

void BBSCache::abortCapture(SessionState &st)
{
    st.state = Idle;
    st.messageAccum.clear();
    st.helpAccum.clear();
    st.currentMsgId = 0;
    st.bbsDetectedFired = false;
}

void BBSCache::onDisconnect(Ui_ListenSession *sess)
{
    if (!sess || !m_sessions.contains(sess))
        return;
    SessionState &st = m_sessions[sess];
    QString node = st.nodeCall;
    st.quiet = false;
    abortCapture(st);
    st.lineBuffer.clear();
    emit disconnected(node);
}

void BBSCache::processLine(Ui_ListenSession *sess, const QString &line)
{
    SessionState &st = m_sessions[sess];

    // The BBS prompt is back: a quiet (No terminal) reply is complete.
    if (st.quiet && detectPrompt(line))
        st.quiet = false;

    // A "Disconnected" line ends the BBS context (node-reported). Abort any
    // in-progress list/message capture so the reconnect/login banner that
    // follows is NOT stored as a bulletin or message body. (A transport-level
    // disconnect is handled the same way via onDisconnect().)
    {
        QString t = line.trimmed();
        if (t.compare("Disconnected", Qt::CaseInsensitive) == 0
            || t.startsWith("*** Disconnected", Qt::CaseInsensitive)
            || t.startsWith("Disconnected from", Qt::CaseInsensitive)) {
            QString node = st.nodeCall;
            abortCapture(st);
            emit disconnected(node);
            return;
        }
    }


    // Re-detect a node switch, but ONLY when at a prompt / freshly connected --
    // NEVER mid-list or mid-message, where a bulletin/body line that happens to
    // match a banner or prompt pattern would wrongly reset the machine and drop
    // nodeDbId (losing the rest of the list). Switch on a connect banner OR a
    // "de CALL>" prompt whose *base* callsign differs from the current node, so
    // connecting to a second BBS is recognised even when its banner isn't.
    if (st.state == Connected || st.state == AtPrompt) {
        QString newCall;
        QString bCall;
        if (detectBanner(line, bCall) && !bCall.isEmpty()
            && baseCall(bCall) != baseCall(st.nodeCall)) {
            newCall = bCall;                      // banner-based switch
        }
        else if (!st.nodeCall.isEmpty()) {
            auto pm = m_rxPrompt.match(line);     // prompt-based switch
            if (pm.hasMatch()) {
                QString pc = pm.captured(1);
                if (!pc.isEmpty() && baseCall(pc) != baseCall(st.nodeCall))
                    newCall = pc;
            }
        }
        if (!newCall.isEmpty()) {
            bbsLog(QString("BBSCache: node switch -> %1 (was %2)")
                   .arg(newCall).arg(st.nodeCall));
            st.state = Connected;
            st.nodeCall = newCall;
            st.nodeDbId = -1;
            st.messageAccum.clear();
            st.currentMsgId = 0;
            st.bbsDetectedFired = false;
            return;
        }
    }

    switch (st.state) {
    case Idle:
    case Connected:
    {
        // Look for BBS banner
        QString nodeCall;
        if (detectBanner(line, nodeCall)) {
            st.state = Connected;
            if (!nodeCall.isEmpty() && nodeCall != st.nodeCall) {
                st.nodeCall = nodeCall;
                st.bbsDetectedFired = false;
            }
        }

        // Extract node callsign from "CALL-N BBS" line (e.g. "K5DAT-1 BBS")
        if (st.nodeCall.isEmpty()) {
            QRegularExpression rxBBSLine("^([A-Z][A-Z0-9]+-\\d+)\\s+BBS");
            auto mb = rxBBSLine.match(line);
            if (mb.hasMatch()) {
                st.nodeCall = mb.captured(1);
                bbsLog(QString("BBSCache: extracted node from BBS line: %1").arg(st.nodeCall));
            }
        }

        // Look for the BBS prompt. A "Connected to BBS" banner (which sets
        // Connected) isn't always present — a LOCAL / Telnet BBS you enter by
        // typing "BBS" at your own node emits no banner at all, so accept the
        // prompt on its own and pull the node call from it. Remote nodes are
        // unaffected: they still reach here via the banner first.
        if (detectPrompt(line)) {
            // If nodeCall wasn't set from banner, extract from prompt
            if (st.nodeCall.isEmpty()) {
                auto pm = m_rxPrompt.match(line);
                if (pm.hasMatch())
                    st.nodeCall = pm.captured(1);
            }
            if (!st.nodeCall.isEmpty()) {
                st.nodeDbId = getOrCreateNode(st.nodeCall);
                QSqlQuery q(m_db);
                q.prepare("UPDATE nodes SET last_connected = ? WHERE id = ?");
                q.addBindValue(QDateTime::currentSecsSinceEpoch());
                q.addBindValue(st.nodeDbId);
                q.exec();
            }
            bbsLog(QString("BBSCache: AtPrompt reached, node=%1 dbId=%2").arg(st.nodeCall).arg(st.nodeDbId));
            st.state = AtPrompt;
            if (!st.bbsDetectedFired) {
                st.bbsDetectedFired = true;
                emit bbsDetected(sess, st.nodeCall);
            }
        }
        break;
    }

    case AtPrompt:
        // Waiting for user command — handled in onCommandSent
        break;

    case ParsingList:
    {
        // Check for prompt (end of list)
        if (detectPrompt(line)) {
            st.state = AtPrompt;
            emit bulletinsUpdated(st.nodeCall);   // list finished — refresh views
            break;
        }

        // Try to parse as bulletin list line
        QVariantMap bulletin;
        if (parseListLine(line, bulletin) && st.nodeDbId > 0) {
            bbsLog(QString("BBSCache: storing bulletin %1 for node %2").arg(bulletin["msg_id"].toString()).arg(st.nodeCall));
            storeBulletin(st.nodeDbId, bulletin);
            m_lastList[st.nodeCall].append(bulletin["msg_id"].toInt());
        } else {
            bbsLog(QString("BBSCache: parseListLine FAILED or nodeDbId invalid (%1) for: %2").arg(st.nodeDbId).arg(line));
        }
        break;
    }

    case ComposingMessage:
    {
        // Wait for prompt to return — BBS sends prompt after message is accepted
        if (detectPrompt(line))
            st.state = AtPrompt;
        break;
    }

    case ReadingFiles:
    {
        if (detectPrompt(line)) {
            m_files[st.nodeCall] = st.filesAccum;
            st.filesAccum.clear();
            st.state = AtPrompt;
            emit filesListed(st.nodeCall);
            break;
        }
        static const QRegularExpression rxFile("^\\s*(\\S+)\\s+(\\d+)\\s*$");
        const QRegularExpressionMatch m = rxFile.match(line);
        if (m.hasMatch())
            st.filesAccum.append(qMakePair(m.captured(1), m.captured(2).toLongLong()));
        break;
    }

    case ReadingFile:
    {
        if (detectPrompt(line)) {
            QString text = st.fileAccum;
            while (text.endsWith('\n')) text.chop(1);
            m_fileText[st.nodeCall][st.fileName] = text;
            st.fileAccum.clear();
            st.state = AtPrompt;
            emit fileRead(st.nodeCall, st.fileName);
            break;
        }
        st.fileAccum.append(line + "\n");
        break;
    }

    case ReadingHelp:
    {
        // The "?" output runs until the next prompt. Accumulate it, then cache
        // the whole block for this node and let any open viewer refresh.
        if (detectPrompt(line)) {
            if (st.nodeDbId > 0 && !st.helpAccum.trimmed().isEmpty()) {
                storeNodeHelp(st.nodeDbId, st.helpAccum);
                emit nodeHelpUpdated(st.nodeCall);
            }
            st.helpAccum.clear();
            st.state = AtPrompt;
            break;
        }
        st.helpAccum.append(line + "\n");
        break;
    }

    case ReadingMessage:
    {
        // Check for end of message
        int endMsgId;
        if (detectMessageEnd(line, endMsgId)) {
            // Store the accumulated message body
            if (st.nodeDbId > 0 && st.currentMsgId > 0) {
                storeMessageBody(st.nodeDbId, st.currentMsgId, st.messageAccum);
                emit messageStored(st.nodeCall, st.currentMsgId);
            }
            st.messageAccum.clear();
            st.currentMsgId = 0;
            st.state = AtPrompt;

            // Consume the trailing prompt if on same line
            break;
        }

        // Check for prompt (message ended without [End of Message] marker)
        if (detectPrompt(line)) {
            if (st.nodeDbId > 0 && st.currentMsgId > 0) {
                storeMessageBody(st.nodeDbId, st.currentMsgId, st.messageAccum);
                emit messageStored(st.nodeCall, st.currentMsgId);
            }
            st.messageAccum.clear();
            st.currentMsgId = 0;
            st.state = AtPrompt;
            break;
        }

        // Accumulate message body
        st.messageAccum.append(line + "\n");
        break;
    }
    }
}

// ============================================================================
// Pattern detection
// ============================================================================

bool BBSCache::detectBanner(const QString &line, QString &nodeCall)
{
    // Pattern 1: "NODENAME:CALL} Connected to BBS" — full LinBPQ banner
    QRegularExpression rxFull("(\\w+):(\\S+)\\}\\s*Connected to BBS");
    auto mf = rxFull.match(line);
    if (mf.hasMatch()) {
        nodeCall = mf.captured(2);  // e.g. VA2OPS-7
        return true;
    }

    // Pattern 2: "*** Connected to NODE-CALL"
    auto m2 = m_rxBanner2.match(line);
    if (m2.hasMatch()) {
        nodeCall = m2.captured(1);
        return true;
    }

    // Pattern 3: "Connected to BBS" alone (node call from prompt later)
    auto m1 = m_rxBanner1.match(line);
    if (m1.hasMatch()) {
        return true;
    }

    // Pattern 3b: "Connected to <CALL-SSID>" without asterisks (e.g. "Connected to K5DAT-1 500 Mode")
    // Require SSID (digit after dash) to avoid matching "Connected to BBS"
    QRegularExpression rxConnCall("\\bConnected to ([A-Z][A-Z0-9]+-\\d+)");
    auto mc = rxConnCall.match(line);
    if (mc.hasMatch()) {
        nodeCall = mc.captured(1);
        return true;
    }

    // Pattern 4: "NODENAME:CALL}" — just the node line
    QRegularExpression rxNode("(\\w+):(\\S+)\\}");
    auto m3 = rxNode.match(line);
    if (m3.hasMatch()) {
        nodeCall = m3.captured(2);
        return true;
    }

    // Pattern 5: "[BPQ-" version banner — confirms we're on a BBS
    auto mb = m_rxBPQVersion.match(line);
    if (mb.hasMatch()) {
        return true;
    }

    return false;
}

bool BBSCache::detectPrompt(const QString &line)
{
    if (m_rxPrompt.match(line).hasMatch())
        return true;

    // Some BBS nodes use a bare '>' prompt instead of 'de CALL>'
    return line.trimmed() == ">";
}

bool BBSCache::parseListLine(const QString &line, QVariantMap &bulletin)
{
    auto match = m_rxListLine.match(line);
    if (!match.hasMatch())
        return false;

    bulletin["msg_id"] = match.captured(1).toInt();
    bulletin["date"] = match.captured(2);
    bulletin["type"] = match.captured(3);
    bulletin["size"] = match.captured(4).toInt();
    bulletin["category"] = match.captured(5);
    bulletin["dist"] = match.captured(6);
    bulletin["from_call"] = match.captured(7);
    bulletin["title"] = match.captured(8).trimmed();

    return true;
}

bool BBSCache::detectMessageEnd(const QString &line, int &msgId)
{
    auto match = m_rxMsgEnd.match(line);
    if (!match.hasMatch())
        return false;

    msgId = match.captured(1).toInt();
    return true;
}

// ============================================================================
// UI access — used by BBSCacheDialog
// ============================================================================

QList<QVariantMap> BBSCache::getCachedBulletins(const QString &node)
{
    QList<QVariantMap> results;

    QSqlQuery q(m_db);
    q.prepare("SELECT b.msg_id, b.date, b.type, b.size, b.category, b.dist, "
              "b.from_call, b.title, (b.body IS NOT NULL) as has_body "
              "FROM bulletins b "
              "JOIN nodes n ON b.node_id = n.id "
              "WHERE n.callsign = ? "
              "ORDER BY b.msg_id DESC");
    q.addBindValue(node);
    q.exec();

    while (q.next()) {
        QVariantMap m;
        m["msg_id"] = q.value(0);
        m["date"] = q.value(1);
        m["type"] = q.value(2);
        m["size"] = q.value(3);
        m["category"] = q.value(4);
        m["dist"] = q.value(5);
        m["from_call"] = q.value(6);
        m["title"] = q.value(7);
        m["has_body"] = q.value(8);
        results.append(m);
    }

    return results;
}

QString BBSCache::getCachedMessage(const QString &node, int msgId)
{
    QSqlQuery q(m_db);
    q.prepare("SELECT b.body FROM bulletins b "
              "JOIN nodes n ON b.node_id = n.id "
              "WHERE n.callsign = ? AND b.msg_id = ?");
    q.addBindValue(node);
    q.addBindValue(msgId);
    q.exec();

    if (q.next())
        return q.value(0).toString();

    return QString();
}

QStringList BBSCache::getKnownNodes()
{
    QStringList nodes;
    QSqlQuery q(m_db);
    q.exec("SELECT callsign FROM nodes ORDER BY last_connected DESC");
    while (q.next())
        nodes.append(q.value(0).toString());
    return nodes;
}

bool BBSCache::hasCache(const QString &node)
{
    QSqlQuery q(m_db);
    q.prepare("SELECT COUNT(*) FROM bulletins b "
              "JOIN nodes n ON b.node_id = n.id "
              "WHERE n.callsign = ?");
    q.addBindValue(node);
    q.exec();
    return q.next() && q.value(0).toInt() > 0;
}


void BBSCache::storeNodeHelp(int nodeId, const QString &text)
{
    if (!m_db.isOpen() || nodeId <= 0)
        return;
    QSqlQuery q(m_db);
    q.prepare("INSERT OR REPLACE INTO node_help (node_id, help_text, updated) "
              "VALUES (?, ?, ?)");
    q.addBindValue(nodeId);
    q.addBindValue(text);
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    q.exec();
}


QString BBSCache::getNodeHelp(const QString &node)
{
    if (!m_db.isOpen())
        return QString();
    QSqlQuery q(m_db);
    q.prepare("SELECT h.help_text FROM node_help h "
              "JOIN nodes n ON n.id = h.node_id WHERE n.callsign = ?");
    q.addBindValue(node);
    if (q.exec() && q.next())
        return q.value(0).toString();
    return QString();
}


qint64 BBSCache::getNodeHelpUpdated(const QString &node)
{
    if (!m_db.isOpen())
        return 0;
    QSqlQuery q(m_db);
    q.prepare("SELECT h.updated FROM node_help h "
              "JOIN nodes n ON n.id = h.node_id WHERE n.callsign = ?");
    q.addBindValue(node);
    if (q.exec() && q.next())
        return q.value(0).toLongLong();
    return 0;
}


QString BBSCache::nodeForSession(Ui_ListenSession *sess)
{
    if (!sess || !m_sessions.contains(sess))
        return QString();
    return m_sessions[sess].nodeCall;
}


QString BBSCache::readCommandForLine(const QString &line)
{
    // A list entry begins "<num> <dd-MMM> <type>" for BOTH bulletins (which
    // then carry a "@dist", e.g. "SITREP @WW") AND personal / other messages
    // (PN, PK, ...) which have NO @dist at all (e.g.
    // "16424 09-Nov PN 15 VA2GWM VA2OPS Test"). For a one-click read we only
    // need the message number, so match loosely on num + date + a type letter
    // and do NOT require the bulletin-only @dist field -- that mandatory "@"
    // was exactly why a personal message (often the newest/first entry) wasn't
    // clickable. Unanchored, so it still works if the line shares a block with
    // other text.
    static const QRegularExpression rx(
        "(\\d+)\\s+\\d{1,2}-\\w{3}\\s+[A-Za-z]",
        QRegularExpression::CaseInsensitiveOption);
    auto m = rx.match(line);
    if (m.hasMatch()) {
        int id = m.captured(1).toInt();
        if (id > 0)
            return QString("R %1").arg(id);
    }
    return QString();
}

void BBSCache::clearCache(const QString &node)
{
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM bulletins WHERE node_id = "
              "(SELECT id FROM nodes WHERE callsign = ?)");
    q.addBindValue(node);
    q.exec();
}

int BBSCache::countOlderThan(const QString &node, int msgId)
{
    QSqlQuery q(m_db);
    q.prepare("SELECT COUNT(*) FROM bulletins WHERE node_id = "
              "(SELECT id FROM nodes WHERE callsign = ?) AND msg_id < ?");
    q.addBindValue(node);
    q.addBindValue(msgId);
    return (q.exec() && q.next()) ? q.value(0).toInt() : 0;
}

int BBSCache::clearOlderThan(const QString &node, int msgId)
{
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM bulletins WHERE node_id = "
              "(SELECT id FROM nodes WHERE callsign = ?) AND msg_id < ?");
    q.addBindValue(node);
    q.addBindValue(msgId);
    if (!q.exec()) return -1;
    bbsLog(QString("BBSCache: cleared %1 bulletins of %2 older than %3")
               .arg(q.numRowsAffected()).arg(node).arg(msgId));
    return q.numRowsAffected();
}

void BBSCache::clearAll()
{
    QSqlQuery q(m_db);
    q.exec("DELETE FROM bulletins");
    q.exec("DELETE FROM sessions");
    q.exec("DELETE FROM nodes");
}
