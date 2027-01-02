"""Python client for the Rylvo engine, standard library only.

    from rylvo import Engine
    with Engine('examples/cove.json') as world:
        print(world.look()['objects'][0])
        world.patch(data={'entities': {'skiff': {'velocity': [2, 0, 0]}}})
        world.step(frames=60)
        png = world.image(640, 360)

Every protocol op is available as a method taking its fields as keyword arguments.
Failures raise RylvoError with the engine's machine-readable code.
"""
import base64
import json
import os
import shutil
import subprocess
from pathlib import Path

__all__ = ['Engine', 'Env', 'RylvoError', 'find_executable']
__version__ = '0.26.0'


class RylvoError(Exception):
    """A failed request; code is stable (invalid_field, not_found, limit, ...)."""

    def __init__(self, code, message):
        super().__init__(f'{code}: {message}')
        self.code = code
        self.message = message


def find_executable():
    """The rylvo binary from RYLVO_EXE or PATH."""
    found = os.environ.get('RYLVO_EXE') or shutil.which('rylvo')
    if not found:
        raise FileNotFoundError('rylvo executable not found; set RYLVO_EXE or add it to PATH')
    return found


class Engine:
    """One rylvo serve session. Use as a context manager or call close()."""

    def __init__(self, scene, exe=None, root=None, cwd=None):
        args = [str(exe or find_executable()), 'serve', str(Path(scene).resolve())]
        if root is not None:
            args += ['--root', str(root)]
        self._proc = subprocess.Popen(args, cwd=cwd, text=True, encoding='utf-8',
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.info = self.call('version')

    def call(self, op, **fields):
        """Send one request and return its result."""
        self._proc.stdin.write(json.dumps(dict(fields, op=op)) + '\n')
        self._proc.stdin.flush()
        line = self._proc.stdout.readline()
        if not line:
            raise RylvoError('engine_stopped', 'the engine process exited')
        reply = json.loads(line)
        if not reply['ok']:
            raise RylvoError(reply.get('code', 'error'), reply['error'])
        return reply['result']

    def __getattr__(self, op):
        if op.startswith('_'):
            raise AttributeError(op)
        return lambda **fields: self.call(op, **fields)

    def image(self, width=1280, height=720):
        """Render the current frame and return PNG bytes (needs a GPU)."""
        return base64.b64decode(self.call('render', inline=True, width=width, height=height)['png'])

    def close(self):
        if self._proc.poll() is None:
            self._proc.stdin.close()
            try:
                self._proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                self._proc.kill()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


class Env:
    """A Gymnasium-style episode loop over an Engine, without depending on Gymnasium.

    act(engine, action) applies an action; observe(engine) returns the observation
    (look() by default); reward(engine, observation) and done(engine, observation)
    score it. Each step advances frames ticks. reset() restores the world captured
    when the Env was created, so episodes are reproducible.
    """

    def __init__(self, engine, act, observe=None, reward=None, done=None, frames=6,
                 max_steps=1000):
        self.engine, self.act, self.frames, self.max_steps = engine, act, frames, max_steps
        self.observe = observe or (lambda e: e.look())
        self.reward = reward or (lambda e, obs: 0.0)
        self.done = done or (lambda e, obs: False)
        self.steps = 0
        engine.checkpoint(name='__env_reset__')

    def reset(self, seed=None):
        self.engine.restore(name='__env_reset__')
        if seed is not None:
            self.engine.patch(data={'seed': seed})
        self.steps = 0
        observation = self.observe(self.engine)
        return observation, {'tick': self.engine.inspect()['tick']}

    def step(self, action):
        self.act(self.engine, action)
        tick = self.engine.step(frames=self.frames)['tick']
        self.steps += 1
        observation = self.observe(self.engine)
        reward = float(self.reward(self.engine, observation))
        terminated = bool(self.done(self.engine, observation))
        truncated = self.steps >= self.max_steps and not terminated
        return observation, reward, terminated, truncated, {'tick': tick}
