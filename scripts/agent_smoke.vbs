' agent_smoke.vbs - step-1 disproof for the VWorlds agent bridge.
' Headless (no sengine, no GUI):  C:\Windows\SysWOW64\cscript.exe //nologo agent_smoke.vbs [mode ...]
'
'   (no args)            PROBE ONLY: CreateObject + Initialize, writes nothing.
'                        Proves the COM registration boundary and stops.
'   local <file> [user]  ConnectLocal an existing local world file, log in,
'                        look/say/move/property, log out. Needs a world built
'                        by create_world.vbs or the server first.
'   net <server> <world> [user]
'                        Same, against a running local server (serverv2).
'
' Calls mirror the in-tree evidence: create_world.vbs (CreateObject,
' Initialize best effort, ConnectLocal), test_persistence.vbs verify
' (Connect("host/World"), World.Connect login), test_connect3.scr
' (User.Container.Name), Chat.vbs DoSay (User.Say). Exit 0 = PASS.
Option Explicit
On Error Resume Next

Dim mode, user
mode = "probe" : user = "AgentSmoke"
If WScript.Arguments.Count > 0 Then mode = LCase(WScript.Arguments(0))

Dim Client, World, Avatar
Set Client = CreateObject("VWSYSTEM.Client.1")
If Err.Number <> 0 Then
    WScript.Echo "FAIL CreateObject(VWSYSTEM.Client.1) 0x" & Hex(Err.Number) & " " & Err.Description
    WScript.Echo "BOUNDARY: no registered build. Build, then run install.bat as Administrator."
    WScript.Quit 1
End If
WScript.Echo "OK CreateObject VWSYSTEM.Client.1"

Client.Initialize
If Err.Number <> 0 Then
    WScript.Echo "NOTE Initialize 0x" & Hex(Err.Number) & " " & Err.Description & " (non-fatal, as create_world.vbs)"
    Err.Clear
Else
    WScript.Echo "OK Initialize, IsConnected=" & Client.IsConnected
End If

If mode = "probe" Then
    WScript.Echo "BOUNDARY OK: COM client is registered. Modes 'local'/'net' exercise a world."
    WScript.Quit 0
End If

If mode = "local" Then
    If WScript.Arguments.Count < 2 Then WScript.Echo "usage: local <file> [user]" : WScript.Quit 2
    If WScript.Arguments.Count > 2 Then user = WScript.Arguments(2)
    Set World = Client.ConnectLocal(WScript.Arguments(1))
ElseIf mode = "net" Then
    If WScript.Arguments.Count < 3 Then WScript.Echo "usage: net <server> <world> [user]" : WScript.Quit 2
    If WScript.Arguments.Count > 3 Then user = WScript.Arguments(3)
    Set World = Client.Connect(WScript.Arguments(1) & "/" & WScript.Arguments(2))
Else
    WScript.Echo "usage: agent_smoke.vbs [probe | local <file> [user] | net <server> <world> [user]]"
    WScript.Quit 2
End If
If Err.Number <> 0 Then
    WScript.Echo "FAIL Connect 0x" & Hex(Err.Number) & " " & Err.Description
    WScript.Quit 1
End If
WScript.Echo "OK world, version: " & World.Version

World.Connect user, ""
If Err.Number <> 0 Then
    WScript.Echo "FAIL World.Connect (login) 0x" & Hex(Err.Number) & " " & Err.Description
    WScript.Quit 1
End If
World.Synchronize : Err.Clear
Set Avatar = World.User
If Avatar Is Nothing Then
    WScript.Echo "FAIL World.User is Nothing after World.Connect"
    WScript.Quit 1
End If
Dim Room
Set Room = Avatar.Container
If Err.Number <> 0 Or Room Is Nothing Then
    Err.Clear
    Set Room = World.Global.DefaultRoom
End If
Err.Clear
Dim roomName
roomName = "(none)"
If Not (Room Is Nothing) Then roomName = Room.Name
WScript.Echo "OK login as " & Avatar.Name & " in room " & roomName

Dim listing, item, names, cnt
cnt = 0
names = ""
If Not (Room Is Nothing) Then
    Set listing = Room.Contents
    If Err.Number = 0 And Not (listing Is Nothing) Then
        For Each item In listing
            names = names & item.Name & " "
            cnt = cnt + 1
        Next
    End If
End If
Err.Clear
WScript.Echo "OK look: room contents (" & cnt & "): " & names

Err.Clear
Avatar.Say "agent smoke: hello"
If Err.Number <> 0 Then
    WScript.Echo "FAIL Say 0x" & Hex(Err.Number) & " " & Err.Description : WScript.Quit 1
End If
WScript.Echo "OK Say"

Dim x0, x1
x0 = Avatar.Position.x
Avatar.Position.x = x0 + 0.5
x1 = Avatar.Position.x
Avatar.Position.x = x0
If Abs(x1 - (x0 + 0.5)) > 0.01 Then
    WScript.Echo "FAIL Position readback: " & x0 & " -> " & x1 : WScript.Quit 1
End If
WScript.Echo "OK Position move+readback " & x0 & " -> " & x1 & " -> restored"

Avatar.Description = "agent smoke"
If Err.Number <> 0 Then
    WScript.Echo "NOTE own Description set refused 0x" & Hex(Err.Number) & " (world permissions)"
    Err.Clear
ElseIf Avatar.Description = "agent smoke" Then
    WScript.Echo "OK property write+readback (Description)"
Else
    WScript.Echo "FAIL Description readback: '" & Avatar.Description & "'" : WScript.Quit 1
End If

World.Disconnect : Err.Clear
Client.Disconnect : Err.Clear
WScript.Echo "PASS agent smoke (" & mode & ")"
WScript.Quit 0

