import pytest

pytestmark = pytest.mark.integration
MODULE = "Floor_and_Ceiling"


def test_extension_reports_online_and_outputs(read_state):
    extension = read_state()[MODULE]
    assert extension["online"] == "true"
    assert extension["testOverApi"] == "true"
    for channel in ("io5", "io6"):
        assert 0 <= float(extension[channel]) <= 100


def test_extension_publishes_all_configured_sensor_keys(api_session, api_base_url, read_state):
    response = api_session.get(f"{api_base_url}/configuration", timeout=10)
    response.raise_for_status()
    sensors = [
        sensor
        for group in response.json()["HeatingSystem"].values()
        if isinstance(group, list)
        for element in group
        for sensor in element.get("sensors", [])
        if sensor.get("extension") == MODULE
    ]
    state = read_state()
    assert sensors
    for sensor in sensors:
        value = state[f'{MODULE}/{sensor["id"]}']
        assert value is None or isinstance(value, (int, float))


def test_extension_rejects_unconfigured_sensor(api_session, api_base_url):
    response = api_session.post(
        f"{api_base_url}/extensions/test-sensors",
        json={"extension": MODULE, "sensors": {"28FF00000000FFFF": 42.0}},
        timeout=10,
    )
    assert response.status_code == 400, response.text
    assert response.json()["error"] == "Sensor is not configured on this extension"
