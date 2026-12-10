#!/usr/bin/env python3
"""Show the state of the ios-sailfish fork's newest GitHub Actions run.

  python oneplus3t/ci-status.py [-w] [seconds]

Token: read from ~/.git-credentials (github.com entry), never printed.
-w: keep polling until the run finishes (default interval 60 s, override with
the seconds argument).
"""
import json, os, re, subprocess, sys, time

REPO = '386283256/ios-sailfish'
PROXY = os.environ.get('CI_PROXY', 'http://127.0.0.1:10808')


def token():
    path = os.path.join(os.path.expanduser('~'), '.git-credentials')
    for line in open(path, encoding='utf-8', errors='replace'):
        m = re.match(r'https://([^@]+)@github\.com', line.strip())
        if m:
            cred = m.group(1)
            return cred.split(':', 1)[1] if ':' in cred else cred
    raise SystemExit('no github.com entry in ~/.git-credentials')


def api(path):
    env = dict(os.environ, https_proxy=PROXY, http_proxy=PROXY)
    r = subprocess.run(['curl', '-s', '-m', '30', '-H',
                        'Authorization: Bearer ' + token(),
                        'https://api.github.com' + path],
                       capture_output=True, text=True, env=env)
    return json.loads(r.stdout or '{}')


def show():
    runs = api('/repos/%s/actions/runs?per_page=1' % REPO).get('workflow_runs') or []
    if not runs:
        print('no runs yet')
        return None
    run = runs[0]
    print('%s  run %s  %s%s' % (run['name'], run['id'], run['status'],
                                '' if run['conclusion'] is None else ' / ' + run['conclusion']))
    print('  ' + run['html_url'])
    for job in api('/repos/%s/actions/runs/%s/jobs' % (REPO, run['id'])).get('jobs', []):
        print('  job %s: %s%s  runner=%s' % (job['name'], job['status'],
                                             '' if job['conclusion'] is None else ' / ' + job['conclusion'],
                                             job['runner_name'] or '-'))
        for s in job['steps']:
            mark = {'completed': 'x', 'in_progress': '>', 'queued': '.'}.get(s['status'], '?')
            tail = '' if s['conclusion'] in (None, 'success') else '  ' + s['conclusion']
            print('    %s %-42s %s%s' % (mark, s['name'], s['status'], tail))
    return run['status']


def main():
    watch = '-w' in sys.argv
    iv = next((int(a) for a in sys.argv[1:] if a.isdigit()), 60)
    while True:
        st = show()
        if not watch or st in ('completed', None):
            return
        print('--- %s, next check in %ds ---' % (st, iv))
        time.sleep(iv)


if __name__ == '__main__':
    main()
