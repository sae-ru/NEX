"""Offline checks for the browser test proxy and optional MySQL launcher."""
import io
from pathlib import Path
import socket
import sys
import unittest
from unittest.mock import Mock, call, patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "experiments/quality"))
sys.path.insert(0, str(ROOT / "tools/optional_packages"))
from acceptance_support import checked_language, send_proxy_response
from worker import mysql_connection


class BrowserFixture(unittest.TestCase):
    def test_sdk_language(self):
        version = dict(schema="nex.discovery/1", kind="field", field="version",
                       language="0.30", value="0.30", toolchain="2.8.0",
                       compiler_build="a" * 64, descriptor_hash="b" * 64)
        self.assertEqual(checked_language(version), "0.30")
        with self.assertRaises(ValueError):
            checked_language(dict(version, language="0.28"))

    def test_invalid_header_rejects_entire_response(self):
        for field in [("Bad Name", "ok"), ("Bad\nName", "ok"), ("X-Test", "a\rb"),
                      ("X-Test", "a\nb"), ("X-Test", "\0"), ("X-Test", "\x7f")]:
            with self.subTest(field=field):
                handler, response = Mock(), Mock(status=200)
                response.getheaders.return_value = [("X-First", "ok"), field]
                send_proxy_response(handler, response, b"test")
                handler.send_error.assert_called_once_with(502, "Invalid backend header")
                handler.send_response.assert_not_called()
                handler.send_header.assert_not_called()
                handler.wfile.write.assert_not_called()

    def test_duplicate_headers_and_body(self):
        for method in ("GET", "HEAD"):
            handler, response = Mock(command=method), Mock(status=200)
            response.getheaders.return_value = [
                ("Content-Type", "text/plain"), ("Set-Cookie", "a=1"),
                ("Set-Cookie", "b=2"), ("Content-Length", "99"),
                ("Transfer-Encoding", "chunked"), ("Connection", "close")]
            send_proxy_response(handler, response, b"")
            handler.send_response.assert_called_once_with(200)
            self.assertEqual(handler.send_header.call_args_list, [
                call("Content-Type", "text/plain"), call("Set-Cookie", "a=1"),
                call("Set-Cookie", "b=2"), call("Content-Length", "0")])
            handler.end_headers.assert_called_once()
            if method == "HEAD":
                handler.wfile.write.assert_not_called()
            else:
                handler.wfile.write.assert_called_once_with(b"")


class MySQLFixture(unittest.TestCase):
    def test_existing_connection_settings(self):
        settings = {"user": "reader", "database": "sample"}
        self.assertEqual(mysql_connection({"connection": settings}), settings)

    @unittest.skipUnless(hasattr(socket, "AF_UNIX"), "requires Unix sockets")
    def test_password_only_added_to_connection(self):
        path = str(Path.cwd() / "credential.sock")
        policy = {"connection": {"user": "reader"}, "password_socket": path}
        with patch("socket.socket") as client:
            channel = client.return_value.__enter__.return_value
            channel.makefile.return_value = io.BytesIO(b"temporary")
            options = mysql_connection(policy)
            channel.connect.assert_called_once_with(path)
            self.assertEqual(options["password"], "temporary")
            self.assertNotIn("password", policy["connection"])
            for bad in [b"", b"x" * 513, b"\xff"]:
                channel.makefile.return_value = io.BytesIO(bad)
                with self.assertRaises(ValueError):
                    mysql_connection(policy)
            for name in ("password", "passwd"):
                with self.assertRaises(ValueError):
                    mysql_connection(dict(policy, connection={name: "other"}))


if __name__ == "__main__":
    unittest.main()
