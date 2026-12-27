"""Run scheduled Linux qualification only after the branch revision changes."""
import json
import os
from pathlib import Path
import subprocess
from urllib.parse import urlencode


def github(path):
    return json.loads(subprocess.check_output(['gh', 'api', path]))


def last_full_run(repository, branch, fetch=github):
    # Successful diagnostic and no-op workflows also appear in this list.
    # Only a successful final job proves the complete workflow passed.
    base = f'repos/{repository}/actions'
    page = 1
    while True:
        query = urlencode(dict(branch=branch, status='success', per_page=100, page=page))
        runs = fetch(f'{base}/workflows/full.yml/runs?{query}')['workflow_runs']
        for run in runs:
            if run['head_branch'] != branch or run['conclusion'] != 'success':
                continue
            if run['display_title'].startswith('Linux diagnostic - '):
                continue
            jobs = fetch(f"{base}/runs/{run['id']}/jobs?per_page=100")['jobs']
            if any(job['name'] == 'linux-full' and job['conclusion'] == 'success' for job in jobs):
                return run
        if len(runs) < 100:
            return None
        page += 1


def decision(repository, branch, sha, fetch=github):
    previous = last_full_run(repository, branch, fetch)
    if previous is None:
        return True, f'No successful full Linux run found for {branch}.'
    link = f"[{previous['head_sha'][:12]}]({previous['html_url']})"
    if previous['head_sha'] == sha:
        return False, f'Skipping Linux builds. {branch} is still at the verified revision {link}.'
    return True, f'Checking {branch} at {sha[:12]}. Last successful full run was {link}.'


if __name__ == '__main__':
    run, message = decision(os.environ['GITHUB_REPOSITORY'], os.environ['GITHUB_REF_NAME'],
                            os.environ['GITHUB_SHA'])
    print(message)
    with Path(os.environ['GITHUB_STEP_SUMMARY']).open('a') as summary:
        print(message, file=summary)
    with Path(os.environ['GITHUB_OUTPUT']).open('a') as output:
        print('run=' + str(run).lower(), file=output)
