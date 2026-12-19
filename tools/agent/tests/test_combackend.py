"""Portable tests for dispatch-only object lookup and native chat handling."""

from pathlib import Path
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from vworlds_agent.combackend import ComBackend, _decode_tell
from vworlds_agent import combackend


class IndexedList:
    """Expose only the IDispatch members of a genuine IPropertyList."""

    def __init__(self, *items):
        self.Count = len(items)
        self.Property = items.__getitem__


class AgentComTests(unittest.TestCase):
    def setUp(self):
        with patch.object(combackend, "_select_com_driver", return_value=("ctypes", None, None)):
            self.backend = ComBackend()

    def test_dispatchable_room_and_offline_lookup(self):
        door = SimpleNamespace(Name="Door")
        room = SimpleNamespace(Name="Lobby", Contents=IndexedList(door), Portals=IndexedList(door),
                               FindWithin=lambda name, quiet: door if name == "Door" else None)
        self.backend.world = SimpleNamespace(Global=SimpleNamespace(Rooms=IndexedList(room)))
        self.assertIs(self.backend.find("Lobby"), room)
        self.assertIs(self.backend.find("Door"), door)
        self.backend.avatar = SimpleNamespace(Container=room)
        self.assertEqual(self.backend.contents(room), [door])
        self.assertEqual(self.backend.portals(room), [door])
        self.assertIs(self.backend.find("Door"), door)
        self.assertIsNone(self.backend.find("Missing"))

    def test_tell_payload_and_page_are_distinct(self):
        source, target = SimpleNamespace(Name="Alice"), SimpleNamespace(Name="Bob")
        for code, kind in [(0, "said"), (1, "action"), (3, "whisper")]:
            self.assertEqual(_decode_tell(IndexedList(source, IndexedList(target), "hello", code)),
                             {"kind": kind, "who": "Alice", "to": "Bob", "text": "hello"})
        self.assertIsNone(_decode_tell(IndexedList(source)))
        self.backend._receive_event("A formatted private message", 5)
        self.assertEqual(self.backend.poll_events(), [
            {"kind": "whisper", "text": "A formatted private message"}])

    def test_ctypes_subscribes_on_both_supported_architectures(self):
        for bits in (32, 64):
            with self.subTest(bits=bits), patch.object(combackend, "BITS", bits), patch(
                    "vworlds_agent.client_site.TellListener") as listener:
                self.backend._advise_sink()
                listener.assert_called_once_with(self.backend.client, self.backend._receive_event)
                self.assertTrue(self.backend.echoes_speech)
                self.backend.disconnect()
                listener.return_value.close.assert_called_once()

    def test_no_native_listener_on_unsupported_or_unavailable_client(self):
        with patch("vworlds_agent.client_site.TellListener", side_effect=RuntimeError("unsupported")):
            self.backend._advise_sink()
        self.assertFalse(self.backend.echoes_speech)
        self.assertEqual(self.backend.poll_events()[0]["kind"], "report")

    def test_failed_login_detaches_before_reuse(self):
        client, listener = Mock(), Mock()
        client.Connect.side_effect = RuntimeError("World is closed")
        with patch.object(self.backend, "_create_client", return_value=client), \
                patch.object(combackend, "BITS", 64), \
                patch("vworlds_agent.client_site.TellListener", return_value=listener):
            with self.assertRaisesRegex(combackend.AgentError, "World is closed"):
                self.backend.connect(world="Fixture")
        listener.close.assert_called_once()
        client.Disconnect.assert_called_once()
        self.assertFalse(self.backend.echoes_speech)


if __name__ == "__main__":
    unittest.main()
