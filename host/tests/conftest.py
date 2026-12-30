import os
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).parents[1]))


@pytest.fixture(scope="session")
def station():
    if "MEGA_PORT" not in os.environ:
        pytest.skip("no hardware: set MEGA_PORT")
    from station import Station
    return Station()


@pytest.fixture
def clean(station):
    station.pico.cmd("ACK 1", "OK")
    station.stim("BAUD 9600")
    return station
