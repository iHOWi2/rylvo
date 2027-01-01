# Rylvo Python client

Standard-library client for the [Rylvo](https://github.com/iHOWi2/rylvo) engine. Install with `pip install ./python`, put `rylvo` on `PATH` or set `RYLVO_EXE`, then:

```python
from rylvo import Engine
with Engine('examples/cove.json') as world:
    print(world.look()['objects'][0])
    world.step(frames=60)
```

Every protocol op is a method taking its fields as keyword arguments; failures raise `RylvoError` with a stable `code`. `Env` wraps an engine in a Gymnasium-style `reset()`/`step()` loop; see `examples/agent.py`.
