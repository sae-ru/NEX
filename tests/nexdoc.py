"""NEXDoc checks checked signatures, Markdown, public boundaries, and source identity."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

COMPILER = Path(sys.argv.pop(1)).resolve()
REPO = Path(__file__).resolve().parent.parent

SOURCE = r'''
/// Public documentation for billing.
module billing;
import "./money.nex" as money;

/// An invoice total.
pub struct Invoice {
  /// Amount in cents.
  cents: i64;
}

/// Stages for an invoice.
pub enum Stage {
  /// An invoice awaiting review.
  Draft;
  /// A numbered invoice has been accepted.
  Approved(number: i64);
}

/// A provider of invoice records.
pub trait InvoiceProvider {
  /// Returns a price in cents.
  /// @param source Source to read.
  fn price(source: Self) -> i64;
}

/// Invoice total rounded by the billing rules.
///
/// @param input Desired total in cents.
/// @returns The invoice.
/// @error E_PRICE The amount is negative.
/// @example
/// ~~~nex
/// assert(unwrap(invoice(3)).cents == 3);
/// ~~~
pub fn invoice(input: i64) -> result<Invoice> {
  if input < 0 { return err("E_PRICE", "negative total"); }
  return ok(Invoice(money::copy(input)));
}

/// Keep this generic declaration only once.
pub fn identity<T>(value: T) -> T { return value; }

/// This comment is detached.

// Ordinary comments detach NEXDoc blocks.
pub fn detached(value: i64) -> i64 { return identity(value); }

/// Private explanation must stay private.
fn helper() -> str { return "private body marker"; }

test fn documented_example() -> unit {
  assert(unwrap(invoice(3)).cents == 3);
}
'''


class NexDoc(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory(prefix="nexdoc-")
        self.addCleanup(self.folder.cleanup)
        self.root = Path(self.folder.name)
        self.source = self.root / "main.nex"
        self.source.write_text(SOURCE, encoding="utf-8")
        (self.root / "nex.json").write_text('{"entry":"main.nex","language":"0.30"}', encoding="utf-8")
        (self.root / "money.nex").write_bytes(
            b"/// Helpers for prices.\r\nmodule money;\r\n\r\n"
            b"/// Returns the original amount.\r\npub fn copy(value: i64) -> i64 { return value; }\r\n"
        )

    def run_cli(self, *arguments, ok=True):
        result = subprocess.run([str(COMPILER), *arguments], cwd=self.root,
                                text=True, encoding="utf-8", capture_output=True, timeout=90)
        self.assertEqual(result.returncode == 0, ok, result.stdout + result.stderr)
        return result.stdout

    def api(self, *arguments):
        return json.loads(self.run_cli("doc", *arguments, "--json"))

    def test_public_api_and_format(self):
        live = self.api()
        self.assertEqual(live["schema"], "nex.documentation/1")
        self.assertFalse((self.root / ".nex").exists())
        modules = {item["name"]: item for item in live["modules"]}
        self.assertEqual(set(modules), {"billing", "money"})
        self.assertEqual(modules["money"]["doc"]["description"], "Helpers for prices.")
        self.assertEqual(modules["money"]["declarations"][0]["doc"]["description"], "Returns the original amount.")
        api = {item["name"]: item for item in modules["billing"]["declarations"]}
        self.assertEqual(set(api), {
            "billing::Invoice", "billing::InvoiceProvider", "billing::Stage",
            "billing::invoice", "billing::identity", "billing::detached",
        })
        self.assertEqual(api["billing::Invoice"]["members"][0]["doc"]["description"], "Amount in cents.")
        self.assertEqual(api["billing::Stage"]["members"][1]["signature"], "Approved(number: i64)")
        method = api["billing::InvoiceProvider"]["members"][0]
        self.assertEqual(method["name"], "billing::InvoiceProvider::price")
        self.assertEqual(method["doc"]["tags"][0]["name"], "source")
        self.assertEqual(api["billing::detached"]["doc"]["description"], "")
        self.assertEqual(api["billing::identity"]["signature"], "pub fn identity<T>(value: T) -> T")
        entry = self.api("--symbol", "billing::invoice")["modules"][0]["declarations"][0]
        self.assertEqual(entry["signature"], "pub fn invoice(input: i64) -> result<Invoice>")
        self.assertEqual(entry["parameters"], [{"name": "input", "type": "i64"}])
        self.assertEqual([t["kind"] for t in entry["doc"]["tags"]], ["param", "returns", "error", "example"])
        markdown = self.run_cli("doc", "main.nex")
        self.assertIn("**Parameter \x60input\x60** Desired total in cents.", markdown)
        self.assertIn("assert(unwrap(invoice(3)).cents == 3);", markdown)
        self.assertNotIn("private body marker", markdown)
        self.assertEqual(self.run_cli("doc", "--output", "reference.md"), "")
        self.assertEqual((self.root / "reference.md").read_text(encoding="utf-8"), markdown)
        self.run_cli("test", "--interpreter-only", "--symbol", "billing::documented_example")
        self.run_cli("fmt", "main.nex", "--write", "--json")
        formatted = self.api("--symbol", "invoice")["modules"][0]["declarations"][0]
        self.assertEqual(formatted["doc"], entry["doc"])

    def test_archive_and_identity(self):
        original = self.api()
        retained = json.loads(self.run_cli("check", "--json"))["revision"]
        graph_before = hashlib.sha256((self.root / ".nex/graph.db").read_bytes()).hexdigest()
        self.source.write_text(SOURCE.replace("Desired total", "Requested total"), encoding="utf-8")
        edited = self.api()
        self.assertEqual(edited["revision"], retained)
        self.assertNotEqual(edited["documentation_hash"], original["documentation_hash"])
        archive = self.api("--revision", retained)
        self.assertEqual(archive["documentation_hash"], original["documentation_hash"])
        self.assertEqual(hashlib.sha256((self.root / ".nex/graph.db").read_bytes()).hexdigest(), graph_before)

    def test_errors(self):
        self.source.write_text(SOURCE.replace("@param input", "@param missing"), encoding="utf-8")
        diagnostic = json.loads(self.run_cli("doc", "--json", ok=False))
        self.assertEqual(diagnostic["code"], "E_DOC_TAG")
        self.assertIn("missing", diagnostic["message"])
        diagnostic = json.loads(self.run_cli("doc", "--symbol", "helper", "--json", ok=False))
        self.assertEqual(diagnostic["code"], "E_DOC_SYMBOL")

    def test_sdk_reference(self):
        result = self.api("--kind", "stdlib", "--symbol", "std::time::parse_iso8601")
        self.assertEqual(result["kind"], "stdlib")
        self.assertEqual(result["modules"][0]["declarations"][0]["doc"]["tags"][0]["name"], "value")
        self.assertFalse((self.root / ".nex").exists())
        committed = (REPO / "docs/stdlib-api.md").read_text(encoding="utf-8")
        self.assertEqual(self.run_cli("doc", "--kind", "stdlib"), committed)


if __name__ == "__main__":
    unittest.main()
