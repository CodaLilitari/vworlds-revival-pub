"""VWorlds agent bridge: presence-shaped tools over the existing COM layer.

The session and tool semantics mirror OpenVChat's openvchat_mcp
(presence.py / tools.py): connect, look, say, whisper, walk, go_to,
portal, wait and leave, here named vworlds_*. The real backend calls
VWSYSTEM.Client.1 through IVWClient, IWorld and IThing.

combackend.ComBackend runs on matching 32- or 64-bit Windows Python with
an accessible COM runtime. pywin32 is optional. The built-in x64 ctypes
driver also receives native speech events.

fakeworld.FakeBackend is an in-memory world for tests and MCP dry runs
on any machine. Use --fake or VWORLDS_AGENT_FAKE=1.
"""

__version__ = "0.1.0"
