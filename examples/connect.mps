// SPDX-License-Identifier: GPL-2.0-or-later
// Mystic 1.12 A48, before login. Set the port to your local Telnet listener.
// Only SSH enters the bridge. The inner Telnet node must skip this branch.
Begin
  If ServerType = 2 Then Begin
    MenuCmd('IT', '/addr=127.0.0.1 /port=2323 /PROMPT');
    MenuCmd('GI', '');
  End;
End.
