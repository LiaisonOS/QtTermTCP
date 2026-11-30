#ifndef BBSCACHE_H
#define BBSCACHE_H

#include <QObject>
#include <QPair>
#include <QMap>
#include <QList>
#include <QVariantMap>
#include <QSqlDatabase>
#include <QRegularExpression>

// Forward declaration — Ui_ListenSession is defined in QtTermTCP.h
struct Ui_ListenSession;

// Global pointer — accessible from C functions in TermTCPCommon.cpp
class BBSCache;
extern BBSCache *g_bbsCache;

class BBSCache : public QObject
{
    Q_OBJECT

public:
    explicit BBSCache(QObject *parent = nullptr);
    ~BBSCache();

    // Hook points — called from existing code
    void onDataReceived(Ui_ListenSession *sess, const char *data, int len);
    void onCommandSent(Ui_ListenSession *sess, const QString &cmd);

    // BBS 2.0 "No terminal": a command the window sent is answered without
    // the reply scrolling through the terminal. The reply is still parsed and
    // cached as usual; only the terminal display is skipped. Quiet ends at the
    // next BBS prompt, on any other command, on disconnect, or after 2 min.
    void beginQuiet(Ui_ListenSession *sess);
    bool isQuiet(Ui_ListenSession *sess);
    // The link dropped — abort any in-progress list/message capture so the
    // reconnect/login banner that follows is not stored as a bulletin/body.
    void onDisconnect(Ui_ListenSession *sess);

    // UI access
    QList<QVariantMap> getCachedBulletins(const QString &node);
    // Message numbers of the last list reply (LL, LM, L>, ...) for a node, in
    // the BBS's order - e.g. what LM returned.
    QList<int> lastListIds(const QString &node) const { return m_lastList.value(node); }
    // BBS files (FILES / READ <name>), kept for this QtTermTCP session.
    QList<QPair<QString, qint64>> files(const QString &node) const { return m_files.value(node); }
    QString fileText(const QString &node, const QString &name) const
        { return m_fileText.value(node).value(name); }
    bool hasFileText(const QString &node, const QString &name) const
        { return m_fileText.value(node).contains(name); }
    QString getCachedMessage(const QString &node, int msgId);
    QStringList getKnownNodes();
    bool hasCache(const QString &node);

    // Cached "?" command output for a node (empty if never captured).
    QString getNodeHelp(const QString &node);
    qint64  getNodeHelpUpdated(const QString &node);   // epoch secs, 0 if none
    // Node callsign currently associated with a live session (empty if none).
    QString nodeForSession(Ui_ListenSession *sess);

    // If `line` is a recognised BBS bulletin-list line, return the command that
    // reads it ("R <msgid>"); empty otherwise. Lets the terminal turn a list
    // line into a one-click "read this" (prefill the input box).
    QString readCommandForLine(const QString &line);

    // Session management
    void clearCache(const QString &node);
    // Bulletins of that node numbered below msgId (older): how many, and remove them.
    int countOlderThan(const QString &node, int msgId);
    int clearOlderThan(const QString &node, int msgId);
    void clearAll();

signals:
    void bbsDetected(Ui_ListenSession *sess, const QString &node);
    void sessionReady(const QString &node);
    void nodeHelpUpdated(const QString &node);   // a "?" capture finished
    void messageStored(const QString &node, int msgId);  // an R body was cached
    void bulletinsUpdated(const QString &node);          // an LL/L list finished
    void disconnected(const QString &node);              // link dropped mid-use
    void filesListed(const QString &node);               // a FILES reply finished
    void fileRead(const QString &node, const QString &name);  // a READ <name> finished

private:
    // State machine per session
    enum ParseState {
        Idle,
        Connected,
        AtPrompt,
        ParsingList,
        ReadingMessage,
        ComposingMessage,
        ReadingHelp,           // capturing the output of a "?" command
        ReadingFiles,          // FILES / LISTFILES: "name size" lines
        ReadingFile            // READ <name>: the file's text
    };

    struct SessionState {
        ParseState state;
        QString nodeCall;
        QByteArray lineBuffer;   // raw bytes; decoded UTF-8 per complete line
        QString messageAccum;
        QString helpAccum;      // "?" output accumulated until the next prompt
        QString fileName;       // READ <name> being received
        QString fileAccum;
        QList<QPair<QString, qint64>> filesAccum;
        int currentMsgId;
        int nodeDbId;
        bool bbsDetectedFired;  // guard against double-fire during modal event loop
        bool quiet;             // BBS 2.0 "No terminal": hide the reply until the prompt
        qint64 quietSince;

        SessionState()
            : state(Idle), currentMsgId(0), nodeDbId(-1), bbsDetectedFired(false),
              quiet(false), quietSince(0) {}
    };

    QMap<Ui_ListenSession*, SessionState> m_sessions;

    QMap<QString, QList<int>> m_lastList;   // node -> ids of its last list reply
    QMap<QString, QList<QPair<QString, qint64>>> m_files;   // node -> FILES list
    QMap<QString, QMap<QString, QString>> m_fileText;        // node -> name -> text
    QSqlDatabase m_db;

    // Compiled regex patterns
    QRegularExpression m_rxBanner1;     // "Connected to BBS"
    QRegularExpression m_rxBanner2;     // "*** Connected to <NODE>"
    QRegularExpression m_rxPrompt;      // "de <CALL>>"
    QRegularExpression m_rxListLine;    // Bulletin list line
    QRegularExpression m_rxMsgEnd;      // "[End of Message #ID from CALL]"
    QRegularExpression m_rxBPQVersion;  // "[BPQ-...]"

    // Database operations
    void initDb();
    int getOrCreateNode(const QString &callsign);
    void storeBulletin(int nodeId, const QVariantMap &bulletin);
    void storeMessageBody(int nodeId, int msgId, const QString &body);
    void storeNodeHelp(int nodeId, const QString &text);
    void abortCapture(SessionState &st);   // drop in-progress list/message state

    // Parsing
    void processLine(Ui_ListenSession *sess, const QString &line);
    bool detectBanner(const QString &line, QString &nodeCall);
    bool detectPrompt(const QString &line);
    bool parseListLine(const QString &line, QVariantMap &bulletin);
    bool detectMessageEnd(const QString &line, int &msgId);
};

#endif // BBSCACHE_H
