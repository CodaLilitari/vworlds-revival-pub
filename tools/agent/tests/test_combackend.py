"""The COM backend with a make-believe engine: finding things, and what is left after a login that failed."""

from pathlib import Path
import sys
from types import SimpleNamespace as Thing
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from vworlds_agent import combackend


class IndexedList:
    """Exposes only the IDispatch members of a genuine IPropertyList."""

    def __init__(self, *items):
        self.Count = len(items)
        self.Property = items.__getitem__


class AgentComTests(unittest.TestCase):
    def setUp(self):
        with patch.object(combackend.sys, "platform", "win32"):
            self.backend = combackend.ComBackend()

    def test_rooms_and_what_is_in_them(self):
        door = Thing(Name="Door", IsOfType="Portal".__eq__)
        rock = Thing(Name="Rock", IsOfType=lambda kind: False)
        room = Thing(Name="Lobby", Contents=IndexedList(rock, door),
                     FindWithin=lambda name, quiet: door if name == "Door" else None)
        self.backend.world = Thing(Global=Thing(Rooms=IndexedList(room)))
        self.assertIs(self.backend.find("lobby"), room)
        self.assertIs(self.backend.find("Door"), door)              # nobody is in this world, so every room is searched
        self.backend.avatar = Thing(Name="Mira", Container=room, FindWithin=lambda name, quiet: None)
        self.assertEqual(self.backend.contents(room), [rock, door])
        self.assertEqual(self.backend.portals(room), [door])
        self.assertIs(self.backend.find("Door"), door)
        self.assertIsNone(self.backend.find("Missing"))

    def test_a_failed_login_leaves_nothing_behind(self):
        clients, sites = [Mock(), Mock()], [Mock(), Mock()]
        clients[0].Connect.side_effect = RuntimeError("World is closed")
        self.backend._events.append({"kind": "said", "who": "Bob", "text": "of an earlier visit"})
        with patch.object(combackend.com_dispatch, "dispatch", side_effect=clients), \
                patch.object(combackend.com_dispatch, "ClientSite", side_effect=sites), \
                patch.object(combackend.com_dispatch, "pump_messages"):
            with self.assertRaisesRegex(combackend.AgentError, "World is closed"):
                self.backend.connect(world="Fixture")
            sites[0].close.assert_called_once()
            self.assertIsNone(self.backend.client)
            self.assertEqual(self.backend.poll_events(), [])
            self.backend.connect(world="Fixture")
            sites[1].close.assert_not_called()
            self.backend.disconnect()
        sites[1].close.assert_called_once()


if __name__ == "__main__":
    unittest.main()
