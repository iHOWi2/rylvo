#!/usr/bin/env python3
"""A tiny agent: steer a boat to a buoy with the Rylvo Python client.

    RYLVO_EXE=build/rylvo python3 examples/agent.py

The policy only uses engine queries: query to find the buoy and the boat, and a
raycast ahead of the boat to swerve around obstacles.
"""
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'python'))
from rylvo import Engine, Env  # noqa: E402

SCENE = Path(__file__).with_name('harbour.json')


def position(engine, id):
    return engine.inspect(id=id)['position']


def act(engine, heading):
    speed = 4.0
    engine.patch(data={'entities': {'boat': {
        'velocity': [speed * math.sin(heading), 0, -speed * math.cos(heading)]}}})


def distance(engine, observation=None):
    boat, buoy = position(engine, 'boat'), position(engine, 'buoy')
    return math.hypot(buoy[0] - boat[0], buoy[2] - boat[2])


def policy(engine):
    boat, buoy = position(engine, 'boat'), position(engine, 'buoy')
    heading = math.atan2(buoy[0] - boat[0], -(buoy[2] - boat[2]))
    for swerve in (0, 0.5, -0.5, 1.0, -1.0):  # Look ahead; turn if something is in the way.
        h = heading + swerve
        ahead = engine.raycast(origin=[boat[0], 0.6, boat[2]],
                               direction=[math.sin(h), 0, -math.cos(h)], range=6,
                               water=False, ignore=['boat', 'buoy'])['hit']
        if ahead is None:
            return h
    return heading + math.pi / 2


def main():
    with Engine(SCENE) as engine:
        env = Env(engine, act, observe=lambda e: distance(e), reward=lambda e, d: -d,
                  done=lambda e, d: d < 1.5, frames=15, max_steps=200)
        observation, info = env.reset()
        for step in range(200):
            observation, reward, terminated, truncated, info = env.step(policy(engine))
            if terminated or truncated:
                break
        print({'reached': terminated, 'steps': step + 1, 'tick': info['tick'],
               'distance': round(observation, 2)})
        return 0 if terminated else 1


if __name__ == '__main__':
    sys.exit(main())
