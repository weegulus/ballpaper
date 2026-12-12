"""Read app TOML preferences and JSON protocol/artifact fixtures distinctly."""
import json
import tomllib


def read_data(path):
    text = path.read_text()
    return tomllib.loads(text) if path.suffix == '.toml' else json.loads(text)


def toml_value(value):
    if isinstance(value, dict):
        return '{ ' + ', '.join(json.dumps(k, ensure_ascii=False) + ' = ' + toml_value(v) for k, v in value.items()) + ' }'
    if isinstance(value, list):
        return '[' + ', '.join(map(toml_value, value)) + ']'
    if value is None:
        raise ValueError('TOML has no null value')
    return json.dumps(value, ensure_ascii=False)


def write_data(path, value, **kwargs):
    if path.suffix == '.toml' or path.name == 'buckets.new':
        text = '\n'.join(json.dumps(k, ensure_ascii=False) + ' = ' + toml_value(v) for k, v in value.items()) + '\n'
        # Catch fixture serialization errors before testing the app.
        assert tomllib.loads(text) == value
    else:
        text = json.dumps(value, **kwargs)
    return path.write_text(text)
