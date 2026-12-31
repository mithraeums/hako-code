<p align="center">
  <a href="https://mithraeums.github.io">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="https://mithraeums.github.io/assets/banner-hako-code-night.png"/>
      <img src="https://mithraeums.github.io/assets/banner-hako-code.png" alt="hako-code: a standalone agent for the inner chamber" width="100%"/>
    </picture>
  </a>
</p>

<p align="center">
  <em>A coding agent in one C file. ~900 KB, no runtime, no package manager.<br/>Runs offline on a model you own, and on a phone.</em>
</p>

<p align="center">
  <a href="https://github.com/mithraeums/hako-code/releases"><img src="https://img.shields.io/badge/version-v0.4.11-ece7da?style=flat-square&labelColor=14130f" alt="v0.4.11"/></a>
  <img src="https://img.shields.io/badge/license-GPL--3.0-ece7da?style=flat-square&labelColor=14130f" alt="GPL-3.0"/>
  <img src="https://img.shields.io/badge/C99-single%20file-ece7da?style=flat-square&labelColor=14130f" alt="C99 single file"/>
  <img src="https://img.shields.io/badge/providers-14-ece7da?style=flat-square&labelColor=14130f" alt="14 providers"/>
  <img src="https://img.shields.io/badge/platforms-5-ece7da?style=flat-square&labelColor=14130f" alt="5 platforms"/>
</p>

<p align="center">
  <sub><a href="https://mithraeums.github.io">site</a> &nbsp;·&nbsp; <a href="https://github.com/mithraeums/hako-code/releases">releases</a> &nbsp;·&nbsp; <a href="CHANGELOG.md">changelog</a> &nbsp;·&nbsp; <a href="https://github.com/mithraeums/hako">hako (models)</a> &nbsp;·&nbsp; <a href="https://github.com/mithraeums/hako-edit">hako-edit</a> &nbsp;·&nbsp; <a href="https://github.com/mithraeums/hako-studio">hako-studio</a> &nbsp;·&nbsp; <a href="https://github.com/mithraeums">org</a></sub>
</p>

<br>

<!-- terminal media: real sessions through a pty, drawn in the night terminal at 2x (Code/mithraeums/.claude/web/look/media.py).
     one image per row, width only, never a height: GitHub can shrink them but never stretch them -->
<p align="center">
  <img src="https://github.com/mithraeums/mithraeums.github.io/blob/main/assets/readme-screenshots/hako-code/hero.gif?raw=true" alt="hako on hako-sho, the local model: it writes hello.py, asks before each tool, runs it and prints the first five primes" width="100%"/>
</p>

<p align="center">
  <img src="https://github.com/mithraeums/mithraeums.github.io/blob/main/assets/readme-screenshots/hako-code/menu.png?raw=true" alt="typing a colon opens the command menu under the line" width="100%"/><br/>
  <sub><code>:</code> opens the command menu under the line &nbsp;·&nbsp; <code>/</code> drives the model &nbsp;·&nbsp; every skill is <code>/&lt;skill&gt;</code></sub>
</p>

<p align="center">
  <img src="https://github.com/mithraeums/mithraeums.github.io/blob/main/assets/readme-screenshots/hako-code/theme-picker.gif?raw=true" alt="the theme picker previewing each theme as the highlight moves" width="100%"/><br/>
  <sub><code>:theme</code> previews as you move; the default is your terminal's own colors</sub>
</p>

<p align="center">
  <img src="https://github.com/mithraeums/mithraeums.github.io/blob/main/assets/readme-screenshots/hako-code/models.png?raw=true" alt="the model picker on openrouter, narrowed to claude with a slash" width="100%"/><br/>
  <sub><code>:model</code> lists the provider's own catalog, narrowed with <code>/</code></sub>
</p>


<table>
  <tr>
    <td width="33%" valign="top"><b>Local first.</b><br/><sub>Auto-defaults to any installed <a href="https://github.com/mithraeums/hako">hako</a> model (<code>hako-sho</code> 3B or <code>hako-koi</code> 7B); it runs on your device, no key, no cloud. The agent detects it and just works.</sub></td>
    <td width="33%" valign="top"><b>Single binary.</b><br/><sub>One C file. Builds with <code>gcc -lpthread</code>. Curl on PATH for HTTP. Nothing else linked.</sub></td>
    <td width="33%" valign="top"><b>14 cloud providers when you want them.</b><br/><sub>Anthropic OAuth (Claude Pro/Max sub), GitHub Copilot, GH Models (free), OpenRouter, plus 9 more over OpenAI-compat. Set a key or run a one-line <code>:login</code>, your call.</sub></td>
  </tr>
</table>

<p align="center"><sub><b>—— I ——</b></sub></p>

## Why this exists

Every serious coding agent ships a runtime with it. Hermes pulls Python 3.11, Node, `uv`,
ripgrep and ffmpeg; on Windows it downloads a portable Git too. Claude Code and its
neighbors want Node and npm. They are good tools; they are also a language ecosystem you
have to keep alive on every machine you want to think on.

hako is the same idea built the other way. One C file. It compiles with

```sh
gcc hako.c -o hako -lpthread
```

and the result is a **~900 KB binary (the browser UI inside) that links libc and nothing else**. It talks to fourteen
cloud providers when you want them, and to a 3B model on your own disk when you do not.
It runs on a laptop, on a FreeBSD box, on Windows, and in a 32-bit Linux emulator on an
iPhone: the same source, the same behavior.

|                        | hako                                   | agents that ship a runtime          |
|------------------------|----------------------------------------|-------------------------------------|
| install                | one binary, ~900 KB                    | interpreter + package tree          |
| runtime deps           | libc, pthread, `curl(1)`               | Python and/or Node, plus packages   |
| build from source      | `gcc hako.c -o hako -lpthread`         | a package manager and a lockfile    |
| works with no network  | yes, on local weights                  | usually only as a client            |
| your data leaves       | only to the provider you chose         | varies                              |
| license                | GPL-3.0                                | varies                              |

The wager is simple: an agent is mostly a loop, some JSON, and careful text handling. None of
that needs a runtime. Keeping it in C is what makes it small enough to live anywhere, and
being small enough to live anywhere is the whole point.

<p align="center"><sub><b>—— II ——</b></sub></p>

## Overview

- **Local models run on the native engine: no ollama, no server.** The agent
  starts the [hako engine](https://github.com/mithraeums/hako) as a `hakm --serve`
  child that keeps the model resident and the system prompt's KV prefix warm (on
  disk too, so a cold first turn costs seconds, not minutes). Answers stream token
  by token. No in-process link, no compile flag, no daemon, no socket. Install the
  engine once (`curl -fsSL https://mithraeums.github.io/hakm.sh | sh`, or `make hakm`
  next to a checkout), `hakm pull hako-sho`, and `hako` defaults to the
  **mithraeum** provider on first launch: no key, no `:login`, no config. Small
  models speak their native Qwen `<tool_call>` dialect, and the harness repairs the
  shapes they get wrong. (ollama is also supported as a *separate* optional
  provider, `:login ollama`, for non-hako models.)
- **14 cloud providers when you want them.** Anthropic native (SSE + OAuth via Claude Pro/Max), ChatGPT sign-in (any ChatGPT plan, free included), OpenAI function-calling, GitHub Copilot, GitHub Models (free), OpenRouter (PKCE), Nous Portal (device code), and OpenAI-compat aliases for Gemini, Groq, Cerebras, DeepSeek, Mistral, Together, Fireworks, xAI/Grok, custom. Bare `:login` is a menu: sign-ins first, API keys one level down in `:login api`; `:login <name>` goes straight there. A plain name is a sign-in (`anthropic`, `openai`, `nous`), the same name with `-api` is a key, and you can have both.
- **An input bar that stays out of the way.** Drawn in the normal flow of the terminal (no absolute cursor moves, no scroll region), so a resize or a phone keyboard reflows cleanly. Keep typing while the model works: enter queues a line for when the turn ends, `ctrl+t` puts it into the turn that is running, read after the step it is on. History, `^R` search, kill-word, bracketed paste, `ctrl+g` to finish the line in `$EDITOR`, `ctrl+o` for the whole transcript in a pager, `ctrl+v` to paste an image (or drop its file in) for any provider that can see one.
- **Your terminal's colors by default, the suite's themes when you want them.** `theme=terminal` uses the profile's own 16 colors; `:theme <name>` swaps to one of the shared presets or a custom `theme.<name>.<slot>` theme from the rc, and bare `:theme` opens a picker that recolors as you move (enter keeps it, esc puts the old one back, and it fits even a phone-sized window). The pick is written to the rc, so hake and the studio see it too. One made for the other kind of terminal, washi on a dark one or dracula on a light one, is brought to where it can be read. Truecolor where supported, 256-color fallback otherwise.
- **HAKO.md project context.** Per-project `<cwd>/.hako/HAKO.md` is auto-loaded into the system prompt, the CLAUDE.md equivalent for hako-code. Binary-safe + size-capped (200KB).
- **Trust-gated tools.** `read_file`, `list_dir`, `grep`, `glob`, `write_file`, `edit_file` (str_replace), `edit_lines` (line range), `run_shell` (120s, up to 600 per call), `web_fetch`, `read_skill`, `delegate` (a subagent with its own context: it reads only unless you are in auto mode, cannot start another, and stops after 10 minutes). Per-call `[y]/[n]/[a]` approval, and writes show a diff of what they are about to change before you answer. Untrusted dir = all tools refused; `:trust` once per project.
- **Persistent sessions + [Agent Skills](https://agentskills.io).** Per-cwd session id, 7-day resume, append-only JSONL history. Skills follow the open standard (a folder, a `SKILL.md` with `name` and `description`, loaded by progressive disclosure), so a skill written for any compatible agent works here. Read from `./.hako/skills`, `./.claude/skills`, `./.agents/skills`, `~/.hako/skills`, `~/.claude/skills` and `~/.agents/skills`, nearest first; a skill in two places loads once. Install a whole repository of them with `:skill install owner/repo`.
- **Drop-in in a repo you already set up.** `AGENTS.md`, `CLAUDE.md` or `.claude/CLAUDE.md` in the working directory is read as project context, the first of them that is there, along with `.hako/HAKO.md` if you keep one, and skills already sitting in `.claude/skills` are picked up as-is. Nothing to duplicate, nothing to migrate.
- **Several models on one chat.** Run hako in two panes, `:join` the second to the first's chat, and each keeps its own model: `@name <text>` asks another (`@` completes the live ones), a line without `@` goes to your own unless `:route <name>` sends it elsewhere, and each model hears what the others said, as it is said. A model writes to another the same way, with a line that starts with `@name`, and three models in a row hand it back to you. Memory notes say which one saved them, a hako never writes over a file another changed since it read it, and `:say` is for the people on the chat, not the models (a linked studio page shows it as chat, and tells the hakos apart).
- **In a browser, and on your phone.** `hako --serve` opens [hako studio](https://github.com/mithraeums/hako-studio), the same agent in a page the binary carries. `:remote on` *(invite beta)* shares the session you are in: sign in at hako.mithraeum.studio on any device and you are in the same chat as the terminal, every byte sealed on your own devices. Every tool asks until one side picks auto, and either side can answer. From the phone you can begin another session beside it, in the same folder; `:remote off` ends both.
- **Shows in Rex.** The pane says whether hako is working, waiting on you (an approval or a question) or done, from the same terminal report Claude Code sends (OSC 7501). Sent only where the terminal reads it; `HAKO_STATUS=1` or `0` forces it.
- **Scriptable.** `hako -p "task" --output-format json` prints one JSON object, with the answer and what the whole run used, and exits 0 or 1; `-p -` takes the prompt on stdin. Enough for another tool to drive hako as a subprocess.
- **Measurable.** `hako --bench tools/bench/tools-v1.jsonl` scores tool-call reliability against any provider and prints JSON: *well-formed* (exactly one parseable call) and *correct* (right tool, right argument), including restraint tasks where calling nothing is the right answer. It runs the real parser on a real turn with execution stubbed, so the number is about hako rather than about the benchmark.
- **Asks when it should.** `ask_user` puts a real choice in front of you, rendered through the same arrow-key picker as `:model` and `:theme`. Tool approvals use it too.
- **Self-update.** `hako --update` pulls the latest GitHub release, verifies sha256, atomically replaces the binary. No reinstall, no rebuild.
- **Streaming everywhere.** Anthropic SSE, every OpenAI-compatible provider and the local engine stream live tokens, including through tool calls. The spinner names the tool in flight (`reading main.c`); `anim_style=` picks one of eight.
- **Long sessions on few tokens.** The chat goes up so that the provider reads it back from its cache: in a session of 25 turns 96% of it was. At about 90,000 tokens the model sums up the older part itself, and your own lines, the request it is working on and the latest steps stay word for word. `:compact` does it now, `:usage` shows it, `context_window=` sets another size.
- **Knows what is left.** A Claude or ChatGPT plan's 5 hour and weekly windows, Nous Portal's day, week and month, Copilot's premium requests, an API key's rate ceilings, a prepaid balance: read from each reply and the provider's usage endpoint. ChatGPT's count down, as OpenAI shows them, the others up. `:usage` lists them; `:usage bar` keeps the fullest in the bar, the way studio's ring does.
- **Skills as modes.** Skills load as one-line descriptions and fetch their body on demand, so installing ten costs almost nothing. `:use <skill>` promotes one to a mode: its full instructions go into every reply until `:use none`, and it survives a restart.

<p align="center"><sub><b>—— III ——</b></sub></p>

## Build & Run

### Build

```sh
gcc hako.c -o hako -lpthread        # one-liner

make                                      # cross-OS Makefile (-O0: fast to build, the agent waits on I/O)
make RELEASE=1                            # -O2, what releases ship
make UNIVERSAL=1                          # macOS arm64 + x86_64 fat binary
make WEB=1                                # embed hako studio, for `hako --serve`
make test                                 # the gate: no model, no network, no credentials
make asan                                 # ASan + UBSan build → ./hako_asan
```

> Deps: libc + pthread + `curl(1)` on PATH. No third-party libraries linked.
> More gates: `make test-tty` (a pty harness with a fake engine; python3 + pyte), `make test-serve`, `make fuzz` (the parsers under ASan), `make win-check`, `make wasm-check`.

### Install

```sh
curl -fsSL https://mithraeums.github.io/hako.sh | sh       # the agent
curl -fsSL https://mithraeums.github.io/install.sh | sh    # the whole suite: agent, editor, engine
brew install mithraeums/tap/hako                           # with Homebrew
nix profile install github:mithraeums/hako-code            # with Nix (or nix run)
```

```powershell
irm https://mithraeums.github.io/hako.ps1 | iex            # Windows, in PowerShell
```

Detects OS and arch, downloads the latest release, verifies the sha256 sidecar, drops `hako` into `/usr/local/bin` (or `~/.local/bin`). Where there is no release binary (iSh is 32-bit x86), it builds from source instead (`apk add build-base git curl` first). On Windows it puts `hako.exe` in `%USERPROFILE%\.hako\bin`, beside the engine, and adds that folder to your PATH; commands run there in the `sh` that comes with Git, or in PowerShell. No daemon. No telemetry.

<table align="center">
  <tr>
    <td align="center"><b>macOS</b><br/><sub>universal2 · arm64 + x86_64</sub></td>
    <td align="center"><b>Linux</b><br/><sub>x86_64 · arm64</sub></td>
    <td align="center"><b>FreeBSD</b><br/><sub>x86_64</sub></td>
    <td align="center"><b>Windows</b><br/><sub>x86_64 · PowerShell install</sub></td>
    <td align="center"><b>iSh</b><br/><sub>i686 · built from source</sub></td>
  </tr>
</table>

### First turn

**Local, zero config (recommended):** the engine, one model, launch:

```sh
curl -fsSL https://mithraeums.github.io/hakm.sh | sh   # the engine → ~/.hako/bin/hakm
hakm pull hako-sho                                     # 3B weights, ~1.9 GB, resumable
hako                                                   # finds them and runs locally
> :trust                                               # grant tool access in this project
> list files in this directory
```

**Or wire a cloud provider:**

```sh
hako
> :login anthropic       # OAuth, uses your Claude Pro / Max subscription
> :login github-models   # free for any GitHub account
> :login gemini          # paste a free-tier API key
> :model gemini-3.8-flash
```

Or one-shot:

```sh
hako -p "summarize README.md"
```

Self-update:

```sh
hako --update           # check + atomic-replace if newer
```

<p align="center"><sub><b>—— IV ——</b></sub></p>

## Key Bindings & Commands

### Normal Mode

| Key | Action |
|---|---|
| ← → | move cursor |
| ↑ ↓ | history prev / next |
| Home / End · `^A` / `^E` | line start / end |
| `^U` / `^K` / `^W` | kill to start / end / word |
| `^R` | reverse-incremental history search |
| `^L` | clear screen |
| Backspace · Delete | delete back / forward at cursor |
| `^C` | cancel the line, or stop the turn in flight |
| `^D` (empty) | EOF / exit |
| `^G` | finish the line in `$EDITOR` (`editor=` in `~/.hakorc`) |
| `^O` | the whole transcript, expanded, in a pager (`q` closes) |
| `^T` | while a turn runs: put the line into it, read after its current step (enter waits for the turn to end) |
| Shift+Tab | cycle ask → auto → plan |
| Tab | complete commands, names and paths; with the menu open, take the selected entry |
| Esc | close the command menu (the line stays); stop a reply being read aloud |

*A paste of several lines, or a long one, stands in the line as `[pasted #1, 120 lines]` and is sent whole, as it was.*

### Commands (inside prompt):

`:` runs hako itself; `/` drives the model. Typing either opens a menu under the line
(↑/↓ to move, Tab to take, Esc to close); the wrong prefix still works.

```
:help [cmd]   :q   :update   :remote [on|off|pair]   :mcp [reload]   :memory   :e   :o
:name <chat>   :color <name|off>   :sessions [clear [all]]   :resume <id>   :session [new]
:history   :clear   :undo   :edit   :todo [clear]
:agents   :join [hako or chat]   :as <name>   :route <name|off>   :say <text>   @name <text>
:theme [<name>]   :mode ask|auto|plan   :auto   :tools   :toolgate   :toolmode   :trust   :mouse   :editor   :voice [on|off]
:model [<id>]   :models [all|refresh]   :provider [<name>]   :pull <model>
:login [<prov>|api]   :logout [<prov>]   :accounts   :usage
:skills [reload]   :skill install <url>   :skill uninstall <name>   :use <skill|none>
/compact   /retry   /<skill> [text]      (every installed skill is a / command)
```

Bare `:provider` / `:model` / `:theme` (no argument) open an arrow-key picker; give an argument to set directly. `:help` lists every command from the same table the menu, the editor's code pane and the studio use. A command that would race a running turn (`/retry`, `:clear`, `:model`) runs as soon as the turn ends.

<p align="center"><sub><b>—— V ——</b></sub></p>

## Configuration

### Auth · Trust · State

```
~/.hako/state                              provider, model, settings (mode 0600, no secrets)
~/.hako/credentials                        per-provider api_key / oauth tokens, sealed (XChaCha20-Poly1305, 0600)
~/.hako/credentials.key                    its key where there is no keychain (0600; on a Mac the key is in the login keychain)
~/.hako/skills/                            markdown behaviors (flat or dir-dispatcher)
~/.hako/input_history                      line editor history (last 500)
~/.hako/projects/<encoded-cwd>/state       per-project session id, turn count
~/.hako/projects/<encoded-cwd>/trust       sentinel: tools allowed in this cwd
~/.hako/projects/<encoded-cwd>/sessions/   append-only JSONL session history
~/.hakorc or ~/.config/hako/hakorc         user config ($HAKORC first)
<cwd>/.hakorc                              per-project config, read once the folder is trusted
<cwd>/.hako/HAKO.md                        per-project context (auto-loaded into system prompt)
```

`HAKO_KEYSTORE=file` keeps the credentials key in `credentials.key` even on a Mac (`keychain` insists on the keychain).

### `~/.hakorc`

One file for the whole suite (hako, hake, the studio): the first that exists of `$HAKORC`,
`~/.hakorc` and `~/.config/hako/hakorc`, then the project's own `.hakorc` once the folder is
trusted (it may not set `ai_api_key`, `ai_endpoint`, `ai_auto_approve`, `editor` or a
`*_cmd`). `code.<key>` is hako's own and beats `<key>`; `edit.` and `studio.` are the
others'. Unknown keys are left alone. The pickers write the one key they change, in place.

```
ai_provider=mithraeum        # or anthropic, openai, gemini, ollama, groq, … (:providers)
ai_model=hako-sho
theme=terminal               # the default: your terminal's own colors. code.theme=nord for hako only
term_bg=auto                 # the shade under your lines: asked of the terminal, else the Mac's light or dark look; or dark, light, #rrggbb, off
theme.mine.base=nord         # a custom theme: a preset to start from,
theme.mine.accent=#b89656    # then any slot as #rrggbb, ansi0-15 or default
voice=0                      # 1 reads each finished reply aloud (voice_rate, voice_cmd)
update_check=1               # 0: never ask GitHub for a newer release
mouse=0                      # shared with hake; default off here, it takes the scroll wheel
ai_auto_approve=0            # 0 = ask before tools (shift+tab cycles ask/auto/plan)
show_splash=0
anim_style=pump              # braille dots bar pulse bounce ghost arrows blocks pump
editor=vim                   # for ctrl+g; else $EDITOR
shell_timeout=120            # run_shell deadline in seconds (max 600)
remote_idle=0                # minutes with no device before remote turns off; 0 = never (the default for :remote on, 120 for --serve --token)
usage_bar=1                  # the plan's fullest limit in the bar (5h 31%), and in hake's code pane; :usage bar toggles it
ai_max_tokens=0              # the most one reply may take, its thinking counted in (0 = what suits the model)
ai_stream=1
prompt_cache=1               # Anthropic prompt caching
context_window=0             # tokens a chat may fill before it is summed up at 70% (0 = the model's window, 128000 at most)
```

A key set here beats a stale value in `~/.hako/state`; a project's own saved state still
wins inside that project.

**Three auth paths:**

- **OAuth (subscription / account-bound):** `:login anthropic` (Claude Pro/Max), `:login openai` (ChatGPT, free or paid), `:login copilot` (GitHub Copilot Pro/Business), `:login github-models` (free for any GitHub user), `:login openrouter` (PKCE, auto-issue an OR API key), `:login nous` (Nous Portal, device code). Inference bills against your subscription where applicable; no per-token API key needed.
- **API-key paste:** `:login anthropic-api`, `:login openai-api`, `:login nous-api`, `:login gemini`, `:login groq`, `:login cerebras`, `:login deepseek`, `:login mistral`, `:login together`, `:login fireworks`, `:login xai`, `:login openrouter-api`, `:login custom`. Opens provider console in your browser, prompts with input hidden, persists into the cred store.
- **Local:** hako's own models need no login: `hakm pull hako-sho`, then `:provider mithraeum`. Ollama works too: `:login ollama` (ensure `ollama serve` is running) or `:login ollamacloud` (paste an Ollama key).

Run `:providers` for the full list, which says what is signed in and which keys are saved. `:models` lists the active provider's live catalog (its own listing endpoint, cached 24h, `:models refresh` refetches; installed `.mlf2` weights for **mithraeum**), falling back to a built-in list when offline. Bare `:model` opens the picker, where `/` filters as you type. `:accounts` lists saved logins; `:logout [<provider>]` wipes one, the sign-in or the key (`:logout nous-api`). Mid-chat `:provider X` swaps secrets and flattens wire-format-specific message bodies so the conversation survives.

Resolution order: `HAKO_API_KEY` env → `<PROVIDER>_API_KEY` env (for that provider only) → `~/.hako/credentials` (per provider). Legacy `CLAW_*` / `HAKOC_*` env names are read as fallback with a one-shot deprecation warning.

First run in any directory asks for trust. Untrusted = no tool access at all.

### Connection Matrix

| Provider          | id (`:provider <id>`)            | Auth          | Cost     | Wire format       | Notes                                        |
|---                |---                               |---            |---       |---                |---                                           |
| Anthropic         | `anthropic` · `claude`           | OAuth         | sub      | native + SSE      | Claude Pro/Max subscription; live-tested     |
| ChatGPT           | `openai` · `chatgpt` · `codex`   | OAuth         | sub      | OpenAI Responses  | any ChatGPT plan, free too; device sign-in   |
| Anthropic API     | `anthropic-api` · `claude-api`   | paste         | $/tok    | native + SSE      | regular API key, separate from sub           |
| GitHub Copilot    | `copilot` · `github-copilot`    | OAuth         | sub      | OpenAI-compat     | Copilot Pro/Business; device flow            |
| GitHub Models     | `github-models` · `ghmodels`    | OAuth         | free     | OpenAI-compat     | rate-limited; any GH account                 |
| OpenRouter        | `openrouter`                     | OAuth (PKCE)  | $/tok    | OpenAI-compat     | auto-issues user-scoped key; `:free` tier    |
| OpenRouter API    | `openrouter-api`                 | paste         | $/tok    | OpenAI-compat     | paste existing key                           |
| Nous Portal       | `nous`                           | device code   | $/tok    | OpenAI-compat     | many vendors' models; public catalog         |
| Nous Portal API   | `nous-api`                       | paste         | $/tok    | OpenAI-compat     | paste a key from portal.nousresearch.com     |
| OpenAI API        | `openai-api`                     | paste         | $/tok    | function-calling  | regular API key, separate from ChatGPT       |
| Gemini            | `gemini` · `google`              | paste         | free/$   | OpenAI-compat     | generous free tier on AI Studio              |
| Groq              | `groq`                           | paste         | free     | OpenAI-compat     | fast open-weight hosting (gpt-oss, Llama)    |
| Cerebras          | `cerebras`                       | paste         | free     | OpenAI-compat     | ultra-fast inference                         |
| DeepSeek          | `deepseek`                       | paste         | $/tok    | OpenAI-compat     | DeepSeek's own API                           |
| Mistral           | `mistral`                        | paste         | $/tok    | OpenAI-compat     | Mistral Medium / Large / Codestral           |
| Together          | `together`                       | paste         | $/tok    | OpenAI-compat     | aggregator                                   |
| Fireworks         | `fireworks`                      | paste         | $/tok    | OpenAI-compat     | aggregator                                   |
| xAI               | `xai` · `grok`                   | paste         | $/tok    | OpenAI-compat     | Grok API at api.x.ai                         |
| Ollama (local)    | `ollama` · `local`               | none          | local    | native            | needs `ollama serve` running                 |
| Ollama Cloud      | `ollamacloud` · `ocloud`         | paste         | $/tok    | native            | ollama.com hosted                            |
| custom            | `custom`                         | paste         | depends  | OpenAI-compat     | set `ai_endpoint` in `.hakorc`              |

*Three wire formats (native Anthropic, native Ollama, OpenAI-compat).  Quickest paths: (a) **Claude Pro/Max** → `:login anthropic`. (b) **ChatGPT** (free or paid) → `:login openai`. (c) **Copilot Pro** → `:login copilot`. (d) **Free, no card** → `:login github-models`, `:login gemini`, `:login groq`, or `:login ollama`. (e) **Pay-as-you-go** → any paste row.*

### Tool modes

Some smaller / non-tool-tuned models (Mistral 7B, Phi-4, DeepSeek-R1 distills, smaller Gemma / Llama variants) don't reliably emit OpenAI/Anthropic function-calling JSON. Toggle ReAct mode:

```sh
:toolmode prose        # model emits <tool name="X">{...}</tool> blocks in prose (aliases: react, xml)
:toolmode native       # back to native function-calling (default)
```

ReAct mode injects a tool schema in the system prompt and parses `<tool>...</tool>` blocks from the model's response. Each tool call is executed and the result is appended as `<observation tool="X">...</observation>` for the next turn. Works with any instruct-tuned model.

### MCP servers

`~/.hako/mcp.json`, in the shape other agents use:

```json
{ "mcpServers": { "files": { "command": "npx", "args": ["-y", "@modelcontextprotocol/server-filesystem", "."] } } }
```

hako starts each server by its command and offers the model its tools. Every call is asked about with its arguments until you allow that tool for the session, and plan mode runs only the ones a server marks as read-only. `:mcp` lists the servers and their tools, `:mcp reload` starts them again. A server at a url is not started, and neither is any on Windows.

<p align="center"><sub><b>—— VI ——</b></sub></p>

## Skills

```
~/.hako/skills/
├── style.md                  flat skill, whole file injected
└── corp/                     directory skill, SKILL.md is the dispatcher
    ├── SKILL.md
    └── agents/
        ├── CEO.md
        ├── DEV.md
        └── QA.md
```

Directory skills inject only `SKILL.md` plus a `<files>` manifest. The agent reads inner files on demand via `read_skill(skill, path)`: no trust gate (skills are user-installed), path-traversal blocked.

```
:skill install mithraeums/skills      # every skill in the repo, into ~/.hako/skills
:skills                               # what is loaded
:use brief                            # one of them, as a mode, until :use none
```

Browse the catalog: [mithraeums/skills](https://github.com/mithraeums/skills).

<p align="center"><sub><b>—— VII ——</b></sub></p>

## Change Log

### Latest: v0.4.11

- **One folder's address stays out of the next.** With ChatGPT, Nous Portal, OpenRouter or another router used last in one folder, a folder on Claude or on OpenAI took over that address, and sent its key and your message there. The address goes with its provider now, and a Claude folder that saved the wrong one is put right when you open it. In an OpenAI folder that did, say `:provider openai` once. If you use more than one provider, a new key for Claude or OpenAI is the safe choice.
- **An exported key goes to its own provider only.** With `OPENAI_API_KEY` and `GROQ_API_KEY` both set, OpenAI got Groq's. A first start with one key opens on that key's provider, and an exported OpenAI key leaves your ChatGPT, Nous Portal or Copilot sign-in alone.

- **Long sessions for a fifth of the cost.** The whole chat is read back from the provider's cache, with Claude, ChatGPT, OpenAI, Nous Portal and OpenRouter: 96% of it in a session of 25 turns. Nous Portal went from $15.63 to $3.08 there, Claude with a key from $12.86 to $2.92.
- **A summary worth going on with.** At about 90,000 tokens, or with `:compact`, the model at work sums up the older part of the chat. Your own lines, the request it is on and the latest steps stay word for word.
- **Names that say what they are.** `:login openai` is ChatGPT and `:login openai-api` the key, as with `anthropic` and `nous`, and you can have both. The names from before still work.
- **What is left of your plan.** ChatGPT's windows say what is left, as OpenAI shows them. The model lists and prices are this December's.
- **Pictures from tools.** The model sees a picture that a tool returns or that it opens itself.
- **Links to click.** Web addresses and files in a reply are links in Rex, iTerm2, kitty, WezTerm and Ghostty.
- **Your project's notes are read.** `:trust` used to put an empty `.hako/HAKO.md` before the folder's `AGENTS.md` or `CLAUDE.md`. That is gone, `.claude/CLAUDE.md` is read too, and a `.hako/HAKO.md` of your own is read with them, not in their place.
- **What you type shows.** Stop a turn with a line queued, and in the turn that followed nothing you typed was on the screen until it was over.
- **`:clear` clears.** It begins a new chat, and `:sessions` keeps the old one. The next start used to bring all of it back.

### v0.4.10

- **Your keys stay yours.** What you type or paste while hako works goes to your message. A question that opened meanwhile used to take it as its answer, and an enter on its way allowed the call.
- **`--yolo` for one run.** It used to stay on for the folder. Now only what you choose by hand is remembered.
- **Claude with an API key, live.** In a trusted folder its replies came all at once at the end. They stream now, and one that breaks off keeps its words and says why.
- **Claude's newest models, to the end.** With an API key, Opus 5.6, Sonnet 5.6 and Fable 5.2 turned down every message after a turn that wrote a file. They go on now, each step no longer pays for the whole chat again, and the price shown is right.
- **Gone means gone.** A file that hako had read, then deleted or moved, can be written again.
- **A stop stops everything.** It used to end only the step that was running: the reply's other steps still ran, and one could write a file. At "may this run?" ctrl-c did nothing, and enter then allowed it. A stop now ends the whole reply, in the terminal, in the editor's pane, on the page and from a phone.
- **No lost keys.** A control key pressed just as a reply ended could go missing, and what you typed next landed in your message. The transcript, or a menu opened at that moment, stays open too.
- **Resize with a menu open.** It froze hako at the next reply. It no longer does, and an approval is drawn again at the new width.
- **Auto and your phone.** `:help remote` and `hako --serve --token` say what happens: every tool asks until one side picks `:mode auto`, and that ends when remote does.
- **Windows runs commands.** None ever ran there. They run in the `sh` that comes with Git, or in PowerShell where there is no Git, and a stop ends one with all it started. Escape closes a menu at once, `ctrl+g` opens an editor, and `:pull` fetches a model.
- **Another session, from your phone.** In a folder you share with `:remote on`, a phone can begin a second one, with a chat of its own.
- **Lists that list.** `:sessions` shows the folder's chats again. In the browser's own chats your skills and past chats are there, and `:skill install` works. `:skill uninstall` takes out what it put in.
- **A busy server is asked again.** Once, a second later, with every provider. An error in the middle of a reply is said, and the words before it are kept.
- **MCP tools with a Claude sign-in.** The model was not told of them there.
- **Themes for both kinds of terminal.** Washi can be read on a dark one, and dracula on a light one.
- **Plan usage that is right.** Nous Portal's shows its day, week and month, and every provider's is renewed, dated and yours.
- **Updates that arrive.** `hako --update` works where `/tmp` is a disk of its own. If 0.4.9 stops there with "atomic replace failed", run the install line once.

### v0.4.9

- **Whole, both ways.** In studio, on your phone and in the editor's pane, a reply over about 4,000 characters lost its end once it finished, and a long prompt lost its own. Both arrive whole now, quotes and line breaks as you typed them, and so does a long command you are asked to allow. Text pasted in the terminal keeps its lines and its length.
- **MCP servers, asked about properly.** A server's tool says what it is given before it runs, and "always" covers that one tool. It used to count as reading a file, so one "always read" let every server's tools run unasked. The whole client is tested end to end now, and a dozen faults are gone with it.
- **Text stays text, files stay in.** A reply, a file or a web page can no longer slip your terminal a command, such as setting the clipboard, and a link in a project no longer takes hako's file tools out of it.
- **Edits that keep the file.** One changed line in a file over 4 MB used to cost the rest of it. Edits read all of a file, take part of a line, and keep its line endings.
- **A terminal that keeps them.** Resizing the window or opening the transcript while hako replied could erase part of the reply. It no longer does, and a paragraph taller than the window shows once.
- **What a turn costs.** The spinner counts calls, tokens and price from the first call, the line after a turn says the total, and the bar says how full the context is.
- **What an edit changed.** In auto mode an edit shows its diff under the result, in studio too.
- **Big files in parts.** `read_file` takes a range of lines, a copy of a file that has changed since leaves the chat, and long command output keeps its start and its end.
- **Back where you were.** With studio v0.2.7, a phone that comes back to a chat is sent only what it missed, and pictures, sound and video in a reply show in the chat.
- **Qwen3.5.** With engine v0.0.15 its weights get their own chat format, MCP tools included.

### v0.4.8

- **Windows that starts.** The Windows release now starts on a stock Windows. It needed a file only build machines have, and the release checks had a copy. A PowerShell line installs it, and the bar's mark reads in the old console.
- **Updates that update.** `hako --update` works again everywhere, on Windows too. A copy from Homebrew, Nix, an Arch package or winget is left to that manager, and hako tells you its update command.
- **Install your way.** `irm https://mithraeums.github.io/hako.ps1 | iex` on Windows, `nix profile install github:mithraeums/hako-code` with Nix.
- **Claude through a router, cached.** Claude through Nous or OpenRouter is prompt cached now, so a long tool turn no longer pays for the whole chat at full price every step.
- **A phone in a shared session.** It is told plainly that a new chat starts at the desk. The desk no longer repeats the refusal, and hears when the account link comes back.
- **Resumed chats read right.** No old sign-in or update lines, and no `u00e9` in place of an é.

### v0.4.7

- **ChatGPT keeps working.** With a ChatGPT sign-in, GPT gets hako's tools as real function calls, so a task runs to the end instead of stopping after each step to say what it would do next.
- **Room to work.** A cloud model gets up to 100 tool steps a turn (a local model keeps 25), and Claude and GPT-5 write a big file in one reply. hako says when your plan's window passes 80 and 90 percent, and when a rate limit lifts.
- **Chats that hold.** Studio on your computer or your phone shows the chat hako picked back up, a new chat is a new chat, view all lists every folder's chats, and a phone that reconnects shows the whole chat.
- **Nothing lost on a bad connection.** A message sent from your phone as its network drops is sent again and runs once.
- **Sturdier underneath.** A file is written whole or not at all, a local model no longer stalls after hundreds of turns, and what the fuzzer and the sanitizers found is fixed.
- **Claude sign-in.** A code from any sign-in link works, and a model your sign-in cannot use says so plainly and leaves the list.

### v0.4.6

- **Windows, for real.** Requests reach the provider on a stock install, trust grants, and the terminal has the bar, menus and color it has everywhere else. Until now it only worked where a developer's shell had filled the gaps.
- **`:remote on` on Windows.** A phone drives a Windows hako through the relay the way it drives a Mac: turns, approvals, and picking up again after the link drops.
- **No more "working" forever after a relay hiccup.** When hako's link comes back it tells each phone to connect again, and the page picks up where it left off.
- **Lighter `--serve`.** The studio page inside hako is gzipped, so hako is about a fifth smaller.

### v0.4.5

- **A phone sees the chat so far.** `:remote on` sends what was said before it was turned on, at the desk or in a chat resumed at start, so a page's first look is the whole chat instead of an empty one.
- **Studio on a phone reads like a messenger.** The device's own font, your lines as bubbles, pills over the chat and a bar along the bottom that step aside for the keyboard (iOS 26 too), and a composer that stays put as the keyboard opens.

### v0.4.4

- **Knows what is left.** The plan's usage as each provider reports it: a Claude or ChatGPT plan's 5 hour and weekly windows, Copilot's premium requests, an API key's rate ceilings, an OpenRouter or DeepSeek balance. `:usage` lists them, fullest first; `:usage bar` keeps the headline in the bar, and studio shows it as a ring.
- **A phone can sign in through `:remote`.** A key or sign-in asked from the phone is answered on the phone; the desk's browser and clipboard are left alone.
- **`:remote on` stays on** until `:remote off` or the terminal closes.
- **Two hakos on one chat, from a phone.** A turn never ends without a word (a re-read after an edit runs; a model stuck repeating itself is stopped with a line that says so), each line shows once, an `@name` line ends cleanly, a rename reaches every hako on the chat, and each hako's name has its own color, so who said what reads at a glance.
- `grep` searches a single file given as its path, and the embedded studio has a tab bar on a phone and compact settings.

Every earlier release, and the full detail, is in **[CHANGELOG.md](CHANGELOG.md)**.

<p align="center"><sub><b>—— VIII ——</b></sub></p>

## Contributing
If you share the belief that simplicity empowers creativity, feel free to contribute.

### Contribution is welcome in the form of:
- Forking this repo
- Submitting a Pull Request
- Bug reports and feature requests

Please ensure your code follows the existing style.

### Thank you for your attention.
This project started out of curiosity and as a branch of [hako-edit](https://github.com/mithraeums/hako-edit), a C-based modal text editor. If you hit any issues, feel free to open an issue on GitHub.
Pull requests, suggestions, or even thoughtful discussions are welcome.

<p align="center"><sub><a href="LICENSE">— SEE LICENSE —</a> &nbsp;·&nbsp; GPL-3.0</sub></p>

<p align="center"><sub><em>— deus sol invictus mithras —</em></sub></p>

