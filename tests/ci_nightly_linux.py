"""Selection of the last qualified Linux revision, including no-op nights."""
from pathlib import Path
import sys
import unittest
from unittest.mock import Mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/ci'))
from nightly_linux import decision


def run(number, sha, title='Complete Linux source and installed checks', branch='main', status='success'):
    return dict(id=number, head_branch=branch, head_sha=sha, display_title=title,
                conclusion=status, html_url=f'https://github.com/example/NEX/actions/runs/{number}')


def jobs(status):
    return {'jobs': [{'name': 'linux-full', 'conclusion': status}]}


class Nightly(unittest.TestCase):
    def check_history(self, *responses):
        fetch = Mock(side_effect=responses)
        result, _ = decision('example/NEX', 'main', 'current', fetch)
        self.assertIn('workflows/full.yml/runs?branch=main&status=success', fetch.call_args_list[0].args[0])
        return result

    def test_unchanged_after_skips_and_diagnostics(self):
        history = [run(3, 'current'), run(2, 'current', 'Linux diagnostic - api'), run(1, 'current')]
        self.assertFalse(self.check_history({'workflow_runs': history}, jobs('skipped'), jobs('success')))

    def test_new_revision_after_failed_build_and_successful_diagnostic(self):
        history = [run(5, 'current', status='failure'), run(4, 'current', branch='dev'),
                   run(3, 'current', 'Linux diagnostic - api'), run(2, 'old'), run(1, 'current')]
        self.assertTrue(self.check_history({'workflow_runs': history}, jobs('success')))

    def test_no_qualified_history(self):
        self.assertTrue(self.check_history({'workflow_runs': []}))
        self.assertTrue(self.check_history({'workflow_runs': [run(1, 'current')]}, jobs('skipped')))

    def test_pagination(self):
        diagnostics = [run(i, 'current', 'Linux diagnostic - api') for i in range(101, 1, -1)]
        self.assertFalse(self.check_history({'workflow_runs': diagnostics},
                                            {'workflow_runs': [run(1, 'current')]}, jobs('success')))

    def test_unavailable_history_is_an_error(self):
        with self.assertRaises(OSError):
            decision('example/NEX', 'main', 'current', Mock(side_effect=OSError('unavailable')))


if __name__ == '__main__':
    unittest.main()
