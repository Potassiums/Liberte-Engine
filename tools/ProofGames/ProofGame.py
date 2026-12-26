"""What the scripts beside it share: writing down the steps of a game, driving the editor as an agent does, and
playing with keys. They make the games in tests/Proof. Each game has two scripts: MakeAcorns.py writes
tests/Proof/Acorns/Build.json, the calls that an agent makes one after the other to get the game, and PlayAcorns.py
does that, plays the game, and writes down what it pressed (Play.json) and what the game's scripts said (Said.txt).
The tests repeat both. Needs only Python itself and a build. Run from the project's folder:

    python tools/ProofGames/MakeAcorns.py
    python tools/ProofGames/PlayAcorns.py

After a change to the engine that lets things fall, turn or collide another way, the games have to be played again.
CONFIG=Release takes that build. No window opens. Pictures of what was played are put into tests/Output/ProofGames.
"""
import base64
import json
import os
import pathlib
import shutil
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[2]
BIN = ROOT / 'build/windows/bin' / os.environ.get('CONFIG', 'Debug')
OUTPUT = ROOT / 'tests/Output/ProofGames'
WHITE = [1, 1, 1, 1]


class Steps(list):
    """Calls of tools. `keep` names an answer's field, so that later steps can use it: $Name."""

    def __call__(self, tool, keep=None, **arguments):
        step = {'Tool': tool}
        if arguments:
            step['With'] = arguments
        if keep:
            step['Keep'] = keep if isinstance(keep, dict) else {keep: 'Entity'}
        self.append(step)

    def write(self, game):
        text = '[\n' + ',\n'.join('\t' + json.dumps(step, ensure_ascii=False) for step in self) + '\n]\n'
        path = ROOT / 'tests/Proof' / game / 'Build.json'
        path.write_text(text, encoding='utf-8', newline='\n')
        print(f'{path}: {len(self)} steps')


def linear(text, factor=1):
    """A colour as it is written everywhere, #rrggbb, as the engine calculates with it."""
    parts = [int(text[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    return [round((x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4) * factor, 4) for x in parts]


def note(number):
    return round(440 * 2 ** ((number - 69) / 12), 2)


def run(notes, each, length, shape='Square', volume=0.2, start=0.0):
    """Notes one after the other."""
    return [{'Start': round(start + i * each, 4), 'Frequency': note(n), 'Seconds': length, 'Shape': shape,
             'Volume': volume, 'Release': round(length * 0.8, 4)} for i, n in enumerate(notes)]


def glide(low, high, seconds, shape='Triangle', volume=0.4, **more):
    return dict({'Frequency': low, 'EndFrequency': high, 'Seconds': seconds, 'Shape': shape, 'Volume': volume,
                 'Release': round(seconds * 0.8, 4)}, **more)


class Agent:
    """The editor without a window, and nothing of it but its tools."""

    def __init__(self):
        OUTPUT.mkdir(parents=True, exist_ok=True)
        self.errors = OUTPUT / 'Editor.log'
        self.pictures = []
        self.calls = 0
        environment = dict(os.environ, ENGINE_USER_FOLDER=str(OUTPUT / 'User'))
        self.process = subprocess.Popen([str(BIN / 'TestStarter.exe'), 'editor', '--mcp'], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=open(self.errors, 'w'), cwd=str(BIN),
                                        env=environment)
        self.ask('initialize', {'protocolVersion': '2025-06-18', 'capabilities': {},
                                'clientInfo': {'name': 'ProofGame', 'version': '1'}})

    def ask(self, method, parameters):
        self.calls += 1
        message = {'jsonrpc': '2.0', 'id': self.calls, 'method': method, 'params': parameters}
        self.process.stdin.write((json.dumps(message) + '\n').encode())
        self.process.stdin.flush()
        while True:
            line = self.process.stdout.readline()
            if not line:
                raise SystemExit('the editor has ended: ' + self.errors.read_text()[-2000:])
            answer = json.loads(line)
            if answer.get('id') == self.calls:
                return answer

    def use(self, tool, **arguments):
        answer = self.ask('tools/call', {'name': tool, 'arguments': arguments})
        if 'error' in answer:
            raise RuntimeError(f'{tool}: {answer["error"]}')
        content = answer['result']['content']
        texts = [part['text'] for part in content if part['type'] == 'text']
        if answer['result'].get('isError'):
            raise RuntimeError(f'{tool} {json.dumps(arguments)[:300]}\n   -> {" ".join(texts)}')
        self.pictures = [part['data'] for part in content if part['type'] == 'image']
        return json.loads(texts[0]) if texts else {}

    def build(self, game, target):
        """All steps of Build.json. Returns what they were told to keep."""
        folder = ROOT / 'tests/Proof' / game
        known = {'Folder': str(target)}

        def fill(value):
            if isinstance(value, dict):
                return {key: fill(part) for key, part in value.items()}
            if isinstance(value, list):
                return [fill(part) for part in value]
            if isinstance(value, str) and value.startswith('$'):
                return known[value[1:]]
            if isinstance(value, str) and value.startswith('@'):
                return (folder / value[1:]).read_text(encoding='utf-8')
            return value

        for i, step in enumerate(json.loads((folder / 'Build.json').read_text(encoding='utf-8'))):
            try:
                answer = self.use(step['Tool'], **fill(step.get('With', {})))
            except (RuntimeError, KeyError) as problem:
                raise SystemExit(f'step {i}: {problem}')
            for name, path in step.get('Keep', {}).items():
                known[name] = answer
                for part in path.split('.'):
                    known[name] = known[name][int(part) if part.isdigit() else part]
        return known

    def close(self):
        self.process.stdin.close()
        self.process.wait(30)


class Player:
    """Builds a game, begins it, and presses keys. All it does is written down."""

    def __init__(self, game, seed=1):
        self.game, self.seed = game, seed
        self.agent = Agent()
        self.folder = OUTPUT / game
        shutil.rmtree(self.folder, ignore_errors=True)
        self.known = self.agent.build(game, self.folder)
        self.record, self.step, self.held = [], 0, {}
        self.agent.use('Play_Start', Paused=True, Seed=seed)

    def go(self, steps):
        self.step += steps
        return self.agent.use('Play_Step', Frames=steps)

    def press(self, **controls):
        """How far each is pressed from now on: 0 lets it go."""
        changed = {name: round(value, 3) for name, value in controls.items()
                   if self.held.get(name, 0) != round(value, 3)}
        for name, value in changed.items():
            self.record.append({'Step': self.step + 1, 'Control': name, 'Value': value})
            self.held[name] = value
        if changed:
            self.agent.use('Play_Press', Controls=[{'Control': n, 'Value': v} for n, v in changed.items()])

    def click(self, name):
        self.record.append({'Step': self.step + 1, 'Click': '$' + name})  # It has another id the next time.
        self.agent.use('Play_Click', Entity=self.known[name])

    def ask(self, lua):
        return self.agent.use('Script_Run', Text=lua).get('Value')

    def numbers(self, lua):
        return [float(part) for part in self.ask(lua).split()]

    def shot(self, name):
        self.agent.use('Render_Screenshot', Width=1280, Height=720, Interface=True)
        path = OUTPUT / f'{self.game}{name}.png'
        path.write_bytes(base64.b64decode(self.agent.pictures[0]))
        print(f'step {self.step}: {path}')

    def finish(self):
        """At the very end, after which the game would go on for a while if it had not ended itself."""
        problems = self.agent.use('Script_Problems')['Problems']
        if problems:
            raise SystemExit(f'scripts were stopped: {problems}')
        said = [line['Message'] for line in self.agent.use('Log_Read')['Lines'] if line['Source'] == 'Script']
        folder = ROOT / 'tests/Proof' / self.game
        lines = ',\n'.join('\t\t' + json.dumps(entry) for entry in self.record)
        text = (f'{{\n\t"Seed": {self.seed}, "Steps": {self.step + 60}, "Width": 640, "Height": 360,\n\t"Input": [\n'
                f'{lines}\n\t]\n}}\n')
        (folder / 'Play.json').write_text(text, encoding='utf-8', newline='\n')
        (folder / 'Said.txt').write_text('\n'.join(said) + '\n', encoding='utf-8', newline='\n')
        print(f'{len(self.record)} inputs in {self.step} steps, and the scripts said {len(said)} lines')
        self.agent.close()
