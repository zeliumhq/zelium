"""GitHub Actions' file commands and workflow commands, written so that a value cannot forge one.

A step talks to the runner through files named in its environment (GITHUB_OUTPUT, GITHUB_ENV,
GITHUB_PATH, GITHUB_STATE, GITHUB_STEP_SUMMARY) and through lines on stdout (::add-mask::,
::warning::). Whatever can write to those files or print those lines can set a later step's
outputs, environment or PATH. Hence:

- set_output() and set_env() write a value that holds a line break between delimiters it cannot
  contain, so that no value adds a second output or variable;
- untrusted_env() is the environment for a process that runs code the job does not trust, such as
  a build or the browser it built: without the file commands' paths and without the job's tokens;
- stop_commands() makes the runner ignore the workflow commands such a process prints.
"""

import contextlib
import os
import re
import secrets
import sys

# The files of the runner's file commands. A process that has one of these paths can set what the
# steps after it see.
FILE_COMMAND_VARS = ('GITHUB_OUTPUT', 'GITHUB_ENV', 'GITHUB_PATH', 'GITHUB_STATE',
                     'GITHUB_STEP_SUMMARY')
# The job's credentials: tokens for GitHub's API and for the runner's own services (artifacts,
# caches, OIDC tokens for attestations).
SECRET_VARS = ('GH_TOKEN', 'GITHUB_TOKEN', 'GH_ENTERPRISE_TOKEN', 'GITHUB_ENTERPRISE_TOKEN')
# ACTIONS_RUNTIME_TOKEN, ACTIONS_ID_TOKEN_REQUEST_TOKEN and _URL, ACTIONS_RESULTS_URL, ...; and
# the remote cache's endpoint and mTLS credentials.
SECRET_PREFIXES = ('ACTIONS_', 'ZELIUM_CACHE_')

_OUTPUT_NAME = re.compile(r'[A-Za-z_][A-Za-z0-9_-]*')
_ENV_NAME = re.compile(r'[A-Za-z_][A-Za-z0-9_]*')


def in_actions(environ=None):
    """Whether this runs in a GitHub Actions job"""
    environ = os.environ if environ is None else environ
    return environ.get('GITHUB_ACTIONS', '').lower() == 'true'


# --- Workflow commands on stdout. ---

def escape_data(text):
    """A workflow command's message, escaped as the runner unescapes it"""
    return str(text).replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A')


def escape_property(text):
    """A workflow command's property value (title=, file=), escaped as the runner unescapes it"""
    return escape_data(text).replace(':', '%3A').replace(',', '%2C')


def command(name, message='', **properties):
    """The line of a workflow command: ::name key=value,...::message"""
    props = ','.join(f'{key}={escape_property(value)}'
                     for key, value in properties.items() if value is not None)
    return f'::{name}{" " + props if props else ""}::{escape_data(message)}'


def _annotate(kind, message, title, file, line, environ, out):
    environ = os.environ if environ is None else environ
    if in_actions(environ):
        print(command(kind, message, title=title, file=file, line=line),
              file=out or sys.stdout, flush=True)
    else:
        where = f'{file}:{line}: ' if file and line else f'{file}: ' if file else ''
        head = f'{title}: ' if title else ''
        print(f'{kind}: {where}{head}{message}', file=out or sys.stderr, flush=True)


def warning(message, *, title=None, file=None, line=None, environ=None, out=None):
    """A warning: an annotation in GitHub Actions, a line on stderr elsewhere"""
    _annotate('warning', message, title, file, line, environ, out)


def error(message, *, title=None, file=None, line=None, environ=None, out=None):
    """An error: an annotation in GitHub Actions, a line on stderr elsewhere"""
    _annotate('error', message, title, file, line, environ, out)


def notice(message, *, title=None, file=None, line=None, environ=None, out=None):
    """A notice: an annotation in GitHub Actions, a line on stderr elsewhere"""
    _annotate('notice', message, title, file, line, environ, out)


def mask(value, out=None):
    """Asks the runner to hide value in the job's log from here on, one line at a time

    Printed in and out of GitHub Actions alike: a build container's stdout reaches the job's log
    without GITHUB_ACTIONS in its environment.
    """
    out = out or sys.stdout
    for line in str(value).splitlines():
        if line.strip():
            print(f'::add-mask::{escape_data(line)}', file=out, flush=True)


@contextlib.contextmanager
def stop_commands(out=None):
    """While it lasts, the runner acts on no workflow command that stdout carries

    For the output of code the job does not trust, which could otherwise print ::add-mask:: or
    ::error:: lines of its own. The token that resumes them is random and printed only here.

    The resume line starts with a newline of its own: a child that ends without one would
    otherwise glue its last line to the token, and the runner would not see the command.
    """
    out = out or sys.stdout
    resume_token = secrets.token_hex(16)
    print(f'::stop-commands::{resume_token}', file=out, flush=True)
    try:
        yield resume_token
    finally:
        print(f'\n::{resume_token}::', file=out, flush=True)


# --- File commands. ---

def _delimiter(value):
    while True:
        delimiter = f'ghadelimiter_{secrets.token_hex(16)}'
        if delimiter not in value:
            return delimiter


def _assignment(name, value):
    value = str(value)
    # The runner reads these files a line at a time, and a lone \r ends a line as well.
    if '\n' not in value and '\r' not in value:
        return f'{name}={value}\n'
    delimiter = _delimiter(value)
    return f'{name}<<{delimiter}\n{value}\n{delimiter}\n'


def _append(var, text, environ):
    environ = os.environ if environ is None else environ
    path = environ.get(var)
    if not path:
        return False
    with open(path, 'a', encoding='utf-8', newline='\n') as file:
        file.write(text)
    return True


def output_name(name):
    """name, when a step output may have it; ValueError otherwise (an argparse type)"""
    if not _OUTPUT_NAME.fullmatch(name):
        raise ValueError(f'invalid output name {name!r}')
    return name


def set_output(name, value, environ=None):
    """Sets a step output; False when there is no GITHUB_OUTPUT (outside GitHub Actions)"""
    return _append('GITHUB_OUTPUT', _assignment(output_name(name), value), environ)


def set_env(name, value, environ=None):
    """Sets an environment variable for the job's later steps; False without GITHUB_ENV"""
    if not _ENV_NAME.fullmatch(name):
        raise ValueError(f'invalid environment variable name {name!r}')
    return _append('GITHUB_ENV', _assignment(name, value), environ)


def add_path(directory, environ=None):
    """Puts a directory in front of PATH for the job's later steps; False without GITHUB_PATH"""
    directory = str(directory)
    if not directory or '\n' in directory or '\r' in directory:
        raise ValueError(f'invalid PATH entry {directory!r}')
    return _append('GITHUB_PATH', directory + '\n', environ)


def summary(markdown, environ=None):
    """Adds Markdown to the step's summary; False without GITHUB_STEP_SUMMARY"""
    markdown = str(markdown)
    if markdown and not markdown.endswith('\n'):
        markdown += '\n'
    return _append('GITHUB_STEP_SUMMARY', markdown, environ)


# --- The environment of untrusted code. ---

def is_sensitive(name):
    """Whether an environment variable lets a process act for the job (case-insensitive)"""
    upper = name.upper()
    return (upper in FILE_COMMAND_VARS or upper in SECRET_VARS
            or upper.startswith(SECRET_PREFIXES))


def untrusted_env(environ=None, *, drop=(), keep=()):
    """A copy of environ for a process that runs untrusted code

    Without the file commands' paths, the job's tokens (see is_sensitive) and the names in drop;
    keep names variables to pass on even so. Names compare without case, as Windows does.
    """
    environ = os.environ if environ is None else environ
    dropped = {name.upper() for name in drop}
    kept = {name.upper() for name in keep}
    return {name: value for name, value in environ.items()
            if name.upper() in kept or not (is_sensitive(name) or name.upper() in dropped)}
