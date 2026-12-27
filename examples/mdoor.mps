// SPDX-License-Identifier: GPL-2.0-or-later
// Mystic 1.12 A48 on Windows. Use GX with Data set to mdoor.
// Change these two paths for your board.
Uses CFG;

Const
  Runner = 'C:\MYSTIC\MDOOR.EXE --no-window ';
  Batch  = '"C:\DOORS\GAME\START.BAT"';

Var
  F : File;
  Ready, Line : String;
  Port : LongInt;

Begin
  If ServerType <> 2 Then Begin
    MenuCmd('D3', Runner + '--telnet "%Pdoor32.sys" ' + Batch + ' %N');
    Exit;
  End;

  // SSH stays in this node. Never reuse a port left by an earlier call.
  Ready := CfgTempPath + 'MDOOR.PORT';
  If FileExist(Ready) Then FileErase(Ready);
  If FileExist(Ready) Then Begin
    WriteLn('Cannot clear the previous door port.');
    Exit;
  End;

  MenuCmd('DD', Runner + '--listen "%PDOOR.SYS" ' + Batch + ' %N');
  Port := 0;
  If FileExist(Ready) Then Begin
    fAssign(F, Ready, 64);
    fReset(F);
    If IOResult = 0 Then Begin
      fReadLn(F, Line);
      fClose(F);
      Port := Str2Int(Line);
    End;
    FileErase(Ready);
  End;

  If (Port < 1) Or (Port > 65535) Then Begin
    WriteLn('The door could not start.');
    Exit;
  End;

  MenuCmd('IT', '/addr=127.0.0.1 /port=' + Int2Str(Port) + ' /PROMPT');
End.
