"""Run jobs with a deadline; kill the process group on timeout, preserve evidence."""
import os
import signal
import subprocess


def run(command, timeout=180, env=None):
    proc = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            text=True, start_new_session=True, env=env)
    try:
        out, err = proc.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        os.killpg(proc.pid, signal.SIGKILL)
        out, err = proc.communicate()
        raise RuntimeError('Timed out: %r\n%s\n%s' % (command, out, err))
    if proc.returncode:
        raise RuntimeError('Exit %d: %r\n%s\n%s' % (proc.returncode, command, out, err))
    return out, err
