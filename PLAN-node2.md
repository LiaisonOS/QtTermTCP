# QtTermTCP — Node 2.0 (and BBS 2.0 "no terminal")

Author: Sylvain Deguire (VA2OPS)

Status: step 1 confirmed at the node 2026-11-25. Step 2 confirmed at the node. Step 3 confirmed at the node (BBS + WX). Step 4 confirmed at the node (BBS tab + Load lock). Confirmed at the node: no node picker in the BBS tab, global No terminal at the top right, Clear on every tab, mail-style reading pane, Compose / Reply. Remaining: step 5 field test over the air. Kept OUT of the overlay until Node 2.0 is complete. Target: LiaisonOS 2.5.

## 1. BBS 2.0 — "no terminal" option

The BBS 2.0 window sends `LL n`, `L a-b`, `R n` over the live session and the
raw exchange scrolls through the terminal today.

- New checkbox in the BBS 2.0 window: **No terminal** — **ON by default**.
- ON: the command the window sends and the BBS's reply are not written to the
  terminal (they are still captured and parsed exactly as today). The terminal
  stays clean.
- OFF: the raw exchange shows in the terminal as it does now (debug/curiosity).
- Mechanism: a window-sent command marks the session "quiet until the next BBS
  prompt"; the terminal write is skipped while quiet.

## 2. Node 2.0 — the node's menu as tabs

A window inside QtTermTCP, like BBS 2.0, for the node the session is connected
to (LinBPQ).

### Tabs

- **Node** tab: the node level itself (its prompt, `?` output).
- One tab per **application** offered by the node (BBS, CHAT, RMS, WX, QRZ,
  ... from the node's `?` menu; BPQ built-in commands such as CONNECT, BYE,
  NODES, PORTS, ROUTES, USERS, MHEARD, INFO are not apps).
- Each app tab is a terminal view of that app (for now), keeping what was
  exchanged in it during this session.
- The **BBS** tab shows the BBS 2.0 view (list + reading pane) as it exists now,
  without a node picker (it is always the node of this connection).
- **No terminal** is one global checkbox at the top right, beside Menu (?)
  (ON by default): what the tabs send and what the session receives while
  Node 2.0 is open stay out of the terminal. The BBS tab has no box of its own.
- BBS reading pane is a mail viewer: a fixed header (From / To / Type on the
  left, Date/Time and Bid right-aligned on the right, the subject across the
  bottom; the header ends at the BBS's Title line, the list row fills gaps)
  and the body as the only scrolling part.
- BBS view bottom bar: **Compose…** (the existing bulletin composer, Target
  BBS = this node's call) and **Reply…** (to the sender: Personal,
  "Re: <title>"; switch Type to Bulletin to answer the group). Send is offered
  only while in the BBS (Node 2.0) / on a live link; otherwise Save to Pending.
- BBS view also: Layout Horizontal / Vertical (list left, message right);
  List… L> / L< / L@ a callsign; My mail (LM) = exactly the last list reply;
  Files… (FILES list, click = READ <name>, read files cached per session);
  commands typed in the BBS tab (R n, LL/LM/L.., FILES, READ name) drive the
  same views. Command fields white in Light and Dark.
- Every tab (Node and apps) has a **Clear** button that empties its view
  (nothing is sent).

### One active app at a time (LinBPQ works that way)

While a user is in an app, the node passes everything to that app — you cannot
jump to another app without leaving the current one first. The exit command is
app-specific (BBS `B`, RMS `B`, CHAT `/B`-style, custom apps their own).

| State | Click another tab | Its **Connect** button | Typing |
|---|---|---|---|
| At node, no app active | opens its view (session history) | enabled: sends `<APP> S` | after Connect succeeds |
| In an app | opens its view **read-only** + banner: *"You're in BBS — quit it first (e.g. `B`) to use QRZ."* | disabled | only in the active app's tab |
| Link down | opens its view read-only | disabled | no |

- Clicking a tab **only views it**. Entering an app is a separate **Connect**
  control on that tab — the same for every app.
- **The user quits the app manually** (types its exit command in the active tab).
- The active app's tab is clearly marked (e.g. green dot).
- Back at the node is detected from the node prompt or BPQ's "returned to node"
  message; a link drop also ends the active app.

### Always enter with the stay flag

Connect sends **`<APP> S`**. BBS, CHAT and RMS are defined without `S` on the
node, so quitting them normally drops the whole connection; entering with `S`
makes every app return to the node prompt when the user quits.

### Node 2.0 apps (signed node applications)

- A LiaisonOS node app signs its banner: `[LiaisonOS:<APP>-<ver>:N2]`.
- Node 2.0 answers `[LiaisonOS:QtTermTCP-2.5:N2]` at the app's first prompt;
  only then the app drops its menus: one command per line, data back as
  `@<APP>|kind|field|...`, every reply closed by `@<APP>|END`. A plain
  terminal never answers, so it keeps the human menus unchanged.
- The signature only identifies; it never triggers an action.
- QtTermTCP: `N2Views.{h,cpp}` (`makeN2View(app)`); the tab shows the view
  once signed (remembered per node: `Node2/<CALL>/n2/<APP>`), a **Raw** box
  shows the text exchange.
- First app: **WX** (`wx.py` on the node, source of truth = the node; changes
  delivered in the key's `2.5/bbs-node/`). Commands: `REGIONS`, `CITIES <abbr>`,
  `GET L,M,abbr,n`, `Q`. View: language, Forecast/Alerts, Prov/State, City, Get;
  current conditions + forecast table, or alerts coloured by severity.
  Regions/cities cached per node.

## 3. Rules

- The **BBS menu is gone** (2026-11-26, VA2OPS's call): Node 2.0 holds the BBS
  (cache, Bulletins… outbox in the BBS tab, node commands). Desktop top toolbar:
  Connect ▾ (the Connect menu stays for its submenus), Disconnect, Node 2.0,
  Directory. The old BBS 2.0 / BBS Cache / Node Commands windows stay in the
  code, only unhooked from the menu.
- Node-side relay/structured data: not part of this (operator's call later).

## Build order

1. BBS 2.0 "No terminal" checkbox (default on).
2. Node 2.0 window: Node tab + app tabs from the `?` menu (parse the cached
   node help; filter built-in commands), per-tab history.
3. Active-app tracking: Connect (`<APP> S`), lock/banner on other tabs, return
   to node / link drop detection.
4. BBS tab = the BBS 2.0 view.
5. Field test on VA2OPS-7 (Telnet first, then over the air).
