# Shift board

A two-column dispatch board. Clicking a task moves it immediately and sends a PUT to the server. Each task numbers its own edits, starting at 1. The server echoes the task key and edit number, and may return a normalized column different from the requested one. A reply can confirm only the currently pending edit for that task. Old, duplicate and unsolicited replies leave the card alone. Independent cards can have requests in flight at the same time. The receipt counter counts decoded replies, including obsolete ones.

Run ./nex test checks.nex --json. app.nex is the NEX browser entry. Public function signatures and the HTTP wire contract are shared with other clients.
