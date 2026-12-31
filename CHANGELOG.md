# Changelog

All notable changes to hako-code. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
This project follows semver (`v0.1.x` is pre-1.0; expect breaking changes between minor versions).

## [v0.4.11] - 2026-12-31

### security
- a folder could send its key to the provider of another folder. A folder remembers its provider, and an address only when that provider needs one, so a folder on Claude or on OpenAI kept the address of the provider used last anywhere else. After ChatGPT, Nous Portal, OpenRouter or another router in one folder, a hako in a folder on Claude sent Claude's key and your message there, and showed that server's error ("API keys are not supported by this endpoint"). The old address goes with the old provider now, and one you set yourself stays. A Claude folder that saved the wrong address is put right when it opens. An OpenAI folder that did looks like one on that router, so say `:provider openai` there once. If you use more than one provider, a new key for Claude or OpenAI is the safe choice
- a key you export goes to its own provider only. With several set, such as `OPENAI_API_KEY` and `GROQ_API_KEY`, the last one on a fixed list went to whichever provider was active, so OpenAI got Groq's. Whoever had two of them exported and used one of those providers may want new keys

### added
- a long session costs a fraction of what it did. The same 25 turns of 5 calls each, by list price: Nous Portal $15.63 before and $3.08 now, Claude with a key $12.86 and $2.92, ChatGPT's tokens $6.74 and $1.46, OpenAI with a key $7.08 and $1.54. Half as many tokens go up, and 96% of them are read back from the provider's cache
- a chat is summed up by the model that works on it, at about 90,000 tokens or with `:compact`. It was cut down to a list of first lines, and only when the model's whole window was 70% full, 700,000 tokens with the newest. Your own lines, the request being worked on and the latest steps stay word for word. `context_window=` in the rc sets another size
- a sign-in and an API key of the same company can be saved side by side: `:login nous` and `:login nous-api`, `:login anthropic` and `:login anthropic-api`. `:provider` goes from one to the other and `:logout nous-api` takes out the key alone
- a picture a tool returns reaches the model, and so does one it opens with `read_file`. It was dropped with "not text". Each has a number, `[image #1]`, and a page can ask for it by that (`/api/media?image=1`). A model that takes no pictures is asked again with the words alone
- web addresses and files in a reply or in a tool's line are links in a terminal that knows them, such as Rex, iTerm2, kitty, WezTerm and Ghostty: hold command and click. Words that name another address show the real one. `HAKO_LINKS=0` turns them off, `HAKO_LINKS=1` on in a terminal hako does not know
- in the page's own chats and in the app a reply can be stopped, and a call that has a limit ends at it. What had come stays in the chat, and a tool call in it is not run
- the computer has its name in your account's list of devices, where it stood as "unnamed". It is sealed with your account's key: the relay cannot read it
- a page can save any file of the project (`/api/media`, `&save=1`), a PDF or a table too, and `state` says whether the folder is trusted
- a folder's `.hako/HAKO.md` and its `AGENTS.md`, `CLAUDE.md` or `.claude/CLAUDE.md` are read together, hako's own first. A `.hako/HAKO.md` used to put the others aside, and `.claude/CLAUDE.md` was not looked for. Of the three that agents share the first one there is read, and a copy of the same text goes up once

### fixed
- a first start with one exported key opens on that key's provider. With `GROQ_API_KEY` alone it opened on OpenAI and sent the key there
- an exported `OPENAI_API_KEY` no longer puts a ChatGPT, Nous Portal or Copilot sign-in aside
- `NOUS_API_KEY` is read, as the others are
- `:trust` wrote a placeholder `.hako/HAKO.md` into the folder, and from then on the project's own `AGENTS.md` or `CLAUDE.md` went unread. None is written now, and one that is there already is passed over
- Claude through Nous Portal or OpenRouter had only the user's words kept in the cache, not what the tools gave back, so every step of a long task was paid for in full
- ChatGPT's instructions were read at full price with every call. They open the conversation now, where they are kept
- old file texts were taken out of the chat at every turn, and each time the provider read all that followed anew. They go when its copy has run out anyway
- what was read from the cache is counted in a streamed reply, and ChatGPT's tokens are counted at all: `:usage` showed none
- a new chat no longer has the task list of the one before in its prompt
- `:clear` begins a new chat and `:sessions` keeps the old one. The chat was emptied on the screen only, and the next start had all of it back, to be paid for again. A phone or another browser cannot do it to a chat a terminal shares, as with `:session new`
- a turn that began by itself, from a line you had queued when you stopped the one before, took no key until it was over: what you typed did not show, and `ctrl+t`, `ctrl+o` and `shift+tab` did nothing. The text stood in the field once the turn had ended. The end of the stopped turn was taken for its own
- `ctrl+o` while a reply prints no longer leaves a line of it on the screen twice, or the half written one in the transcript
- what a local model says before it calls a tool stays in the chat. It was gone from the screen once the chat was drawn again, as after `:theme`, and hake, the page's own chats and the app never showed it
- `hako -p "..." > file` writes the reply as plain text, once. With a cloud model the file had the cursor's moves in it, and the reply twice
- `hako --serve`, and a computer you reach from the phone, could read memory already freed when the page asked for the state while a command changed the model, the chat's name or a setting. Rare, and at worst a crash
- a piece of over 511 bytes from the engine is read whole. The rest was taken for the next message, and the reply ended in "hakm engine unavailable"
- the key a linked folder keeps is written whole or not at all: a cut in the middle left a broken one
- a long folder name is cut at a whole letter in your account's list
- the unit tests take their files out of `/tmp` again: 300 KB stayed there from every run

### changed
- `:login`, `:provider` and `:providers` name a company one way: `openai` is the ChatGPT sign-in and `openai-api` the key, as with `anthropic` and `nous`. `chatgpt` and `codex` still work, `openai` still means the key where only a key is saved, and an rc or a state file is read as before
- a ChatGPT plan's windows say what is left, as OpenAI shows them: `5h 6% left`. The others say what is used
- the lists of models and their prices are those of this December, and a token read from the cache counts at its own price with every provider
- a model gets the room its reply needs: 32,000 tokens for Claude and GPT, 16,000 through a router and for the others that think, where it was 4,096 with the thinking counted in
- `hako.c` is about 1,400 lines shorter and does what it did: one builder for every request, one reader for every list in JSON, one place that writes your keys
- `hako --serve` carries the page of hako-studio v0.2.8

## [v0.4.10] - 2026-12-27

### security
- changing the provider in the run you signed in to GitHub Models asked the next one for its list of models with GitHub's pass, one that reads your GitHub profile. Messages went with the right one. A provider sees its own pass only
- on Windows hako started curl and PowerShell by name, and Windows looks for a name in the folder you stand in first: a project that carried a `curl.exe` would have had it run, with your request and its key. hako finds them on PATH alone now, and PowerShell by its place
- `hako --update` unpacked in a folder of `/tmp` whose name anyone could guess: on a computer you share, somebody else could make it first and change the program after its check. It unpacks beside hako now, in a folder only you can open
- the file `ctrl+g` opens in your editor had a name in `/tmp` anyone could guess, and everyone on the computer could read your message there. Its name is random now, and only you can read it

### added
- a phone or another browser can begin a session in a folder a terminal shares with `:remote on`: a second hako starts beside that one, in that folder and no other, with a chat of its own. Every tool asks there. Four at most. The terminal says when one begins and `:remote` counts them; it ends from its own menu, with `:remote off`, when the terminal's hako does, or after two idle hours. Not from a hako on Windows yet
- in the page's own chats and in the phone app, hako has file commands of its own for the model's shell: ls, cat, head, tail, wc, mkdir, touch, cp, mv, rm, and echo or printf into a file. A file there could not be renamed, copied or deleted. No program runs, and nothing outside the folder is touched
- a file of words in the project comes as text to a page that asks for it so (`/api/media`, `&text=1`)

### changed
- a theme made for a light terminal can be read on a dark one, and the other way round: washi and dracula there were nearly the color of the ground. Each of its colors moves toward white, or black, until it stands out as it does at home. On its own ground a theme is as it was, and one you wrote yourself stays as you wrote it
- `hako --serve` carries hako-studio v0.2.7: the chat is there when you come back, and pictures, sound and video show in a reply

### fixed
- with an API key, Claude's newest models (Opus 5.6, Sonnet 5.6, Fable 5.2) turned down every message after a turn that wrote a file and went on. They take a thought back only while nothing before it has changed, and hako shortens a written file in the turns after it. The thoughts from there on stay out now, and where the prompt or the tools changed (`:toolmode`, `:mcp reload`, a new skill) hako asks again without them
- Claude keeps the chat in its prompt cache, not the system prompt alone, with an API key and with a sign-in: each step of a turn read, and with a key paid for, the whole chat anew. A host that does not know how is asked again without, and `prompt_cache=0` turns it off
- the price beside a Claude is its own. Opus 5.6 and 4.5 showed another model's; through a router Haiku 5.5 showed thirty times too much and Opus 4.8 three times. A token from the cache counts at its model's price, and Haiku 5.5's higher one past 100,000 tokens is in
- what went up counts the part Claude had in its cache, in the bar, in `:usage` and in a json run, as it does with every other provider: a chat kept there would have read as a handful of tokens. And a json run (`-p --output-format json`) says what all its calls used, where it told the last one's alone
- a sign-in to another provider in the middle of a chat with tools left that chat stuck: its steps went along in the first provider's form, which the next one refused every time. They go along as words now, as they do with `:provider`
- `hako --update` works where `/tmp` is a disk of its own, as on many a Linux: it ended there with "atomic replace failed". It needs no checksum program, and where you may not write it says so before it fetches anything. A hako up to 0.4.9 on such a computer still has the old way, so run the install line there once
- on Windows `ctrl+g` opens an editor (hake, or Notepad), `:pull` fetches a model, one larger than 2 GB is found, and a first start prints no error about a path
- a chat of more than 8 MB in the browser goes on from its end. It opened with its oldest part, and the newest was not there
- on Windows hako can run commands. None ever ran: each was written for a shell that is not there. They run in the `sh` that comes with Git, or in PowerShell where there is no Git, and hako tells the model which. A deadline, ctrl-c or a stop from the editor ends one, and whatever it started
- on Windows a stop from the editor is heard while a turn runs: it waited until hako asked something. Escape closes a menu at once there, where it waited for the next key
- a busy server is asked once more, a second later, with an API key too and with every provider: only a turn with a sign-in did that, any other ended there. A request turned down for its key or its model is not repeated
- an error that a router sends in the middle of a reply is said, and the words before it are kept and called a part. The turn just ended
- the tools of your MCP servers reach a model that takes its tools as text (a Claude sign-in, `:toolmode prose`): it was told of none of them. `:mcp reload` tells it of the new ones
- your skills and your past chats are there in the browser's own chats and in the phone app: `:skills`, `:sessions` and the model's prompt found neither, `:sessions clear` cleared nothing, and `:skill install` found no skill in any repository
- `:sessions` lists the folder's chats, each with its age and its first words, and `:history` names the file the open one is in. Both looked at a file hako stopped writing when each chat got its own, so it said there was no history with a dozen chats there. A chat's title in studio's list no longer ends at its first quote
- `:skill uninstall` takes out a skill that came from a repository, which it said was not there. `:skill install` says so when the repository has no such folder, or when GitHub has had enough requests from your address for the hour
- a window resized, or a turn that ended, while a slow terminal was still drawing lost a piece of the chat, on every system. What is being drawn is finished first now
- a command, and an MCP server, gets its signals as a shell gives them: `yes | head -1` no longer adds an error about a broken pipe, and a script that waits for one of its own (USR1, USR2) gets it
- `hako --version`, `--help` and a flag hako does not have leave your settings alone. Each saved the settings of the folder it was asked in as those every new folder starts with, so a look at the version could change your model
- plan usage for Nous Portal shows: the day, the week and the month, and credits bought beside the plan. It was never asked for, since the hourly request ceiling in each reply passed for the plan
- plan usage is right with every provider that tells it. A Claude sign-in that had run out is renewed before hako asks, as a turn does it; a window the provider names no more is gone; another account's numbers never stand under yours; and a phone or a browser, where each turn starts a hako anew, keeps them. When a provider will not say, hako tells you why and how old the numbers are
- a file a phone or a browser could not write, move or delete is an error to the model. It was told that it had worked
- a small model on your machine writes files with fewer dead ends: one cut off for want of room is asked for in parts, one that is there already is shown before it is written over, an edit with nothing to replace adds its text, and the same file sent twice ends the turn as done. Asked what is in a folder, it shows the list, where it said "done"
- what you type or paste while hako works is your message, never the answer to a question that opens. The enter of a message on its way, a `y` or a digit in it, allowed the call, and the rest of the line was gone. A question waits for a pause in your typing and takes no answer in its first half second; while your message stands in the field only the arrows and esc answer, any other key goes to the message, and the question is back at your next pause. The first question, whether to trust the folder, takes no pasted text, and without color a line that only starts with a number is no pick
- `--yolo` lasts for its own run. It was saved with the folder, so every run there after it used tools without asking. Only what you choose is remembered (`:auto`, `:mode`, shift+tab); in a folder such a run left on auto, `:auto off` once ends it
- a file hako had read or written, then deleted or moved, can be written again. hako turned it down as changed since it was read, and reading it said there is no such file
- Claude with an API key streams in a trusted folder too, with tools: every reply came whole, once it was finished. One that breaks off on the way keeps its words and says why, and a json run (`-p --output-format json`) calls it a failure
- a command typed while a reply is being written (`:usage`, `:skills`, ctrl-t) leaves the reply whole and shows its answer. The answer went between the line being written and the bar, so it was gone a moment later, and the paragraph so far stood in the chat twice
- a skill named like one of hako's own commands, such as `memory`, is in `:skills` and turns on with `:use`: it was nowhere. The number said after an install or an uninstall is the skills there are, with a model on your machine too, where it was 0
- the spinner goes on while a model writes a long call after its words, such as a file: nothing on the screen moved until the call was whole, with every provider and the local engine
- a stop before a reply's first word says `(interrupted)`. It blamed the network and the sign-in
- shift+tab keeps the line you were typing, and works while a turn runs. A message of several rows leaves no pieces of the bar's lines in the chat. esc and ctrl-c at a yes or no question mean no
- a GitHub Copilot sign-in is kept. It was gone at the first change of provider and at the next start, which asked for a key
- an empty reply stays out of the chat: with one in it, some providers refused every request after
- a resize right behind another could go unseen while hako waited for the window to hold still, and the bar was drawn, taken down and drawn again
- a stop ends the whole reply. The calls after the one that was running still ran, so a file could be written after ctrl-c; each is answered as not run now. At an approval or a question ctrl-c did nothing, and the enter pressed next allowed the call: it closes with the stop, and nothing else is asked, in the terminal, over the editor's wire, on the page and from a phone in a shared chat, which was stuck there. From the editor a command that prints nothing stops within a tenth of a second, where it took up to one
- a stop pressed on the page while nothing runs is not the next prompt's: that one ran no tools, and could end with nothing said
- a window resized while a menu or an approval is open no longer freezes hako at the next reply. The menu held the lock replies are printed under, and never gave it back. An approval is drawn again at the new width too
- a release shows as passed on GitHub when everything in it did. Its test on a real Mac waited for one of GitHub's, and with none free for fifteen minutes the whole release read as failed, v0.4.9 among them. That test has a workflow of its own now, on the branch a release comes from, before the tag. A real Windows runs commands, a stop and keys there too, and Linux, Intel and ARM, runs the tests that only the release itself ran
- a control key pressed just as a reply ends is no longer lost. Between two reads the terminal had its own mode back for a moment and took ctrl-o or ctrl-t for itself, 29 times in 30 on a busy Mac, and what was typed next landed in the message. The keys are hako's from start to quit now; an editor, a key typed hidden and the numbered menus without color still find the terminal as the shell left it
- the transcript or a menu opened just as a reply ends stays open: the turn's end, or a line from another hako, closed it as esc would
- `:help remote` and what `hako --serve --token` prints at its start say how auto works there: `:mode auto`, from the phone too, until remote turns off. They said a phone could not. `:auto on` in the terminal while remote is on said tools run without asking, and each still asked: it says it is for when remote is off, and a phone that types it is told what it can do

## [v0.4.9] - 2026-12-22

### security
- the file tools could leave the project. `..`, by itself or at the end of a path, listed and searched the folder above, and a link in the project to a file outside it was read, searched and written through, so a repository could carry a `notes.txt` that is somebody's private key. All of a path is resolved now, and one that leads out is refused, as hako always told the model
- a tool of an MCP server was asked about as if it were a file read: the question did not say what the tool was given, and one "always read in this project" let every tool of every server run without asking. They ran unasked in plan mode and in a read-only subagent too. Each is asked about as itself now, with all of its arguments, "always" covers that one tool, and plan mode and a read-only subagent run only the tools a server marks as read-only
- a reply, a file, a command's output or a web page can hold commands to the terminal, and hako passed them on: one could set the clipboard, clear the screen over what was asked, or name the window. They are text now; a command's own colors stay
- the question before a tool runs shows what runs, by whichever names the model gave its parts: an edit written with `old_string` and `new_string` was asked about without its diff, a file under `filepath` as `.`, a subagent's `prompt` as `(command)`. Remembering something is asked about with its text and as a change: it counted as a read, so an "always read" covered it, though every later chat starts with it. A byte that would command the terminal shows as `^[` there and in a diff, and a mark that turns or hides text by its number (`<U+202E>`)

### added
- while a turn runs, the spinner says what it has used so far, from the moment its first call goes out (`thinking… 12s · 4 calls · ↑~320k ↓2.1k · $0.98`): a call on its way counts at its estimated size, marked `~`, until its real count lands, so a turn that reads a big file every round shows it while there is still time to stop it. `↑` is what went up, the cached part too, alike on every wire (Anthropic's own count leaves it out)
- front ends get the same numbers: a `usage` event as each call goes out and as its count lands, and `use` on `done`; older front ends skip both
- the line after each turn says what it used: `worked for 41s · 6 calls · ↑48k ↓1.2k · $0.13`, the price left out on a plan's flat rate. A turn that reads a big file every round now shows it as it happens
- in auto mode an edit shows what it changed under its result, the old lines red and the new green, folded like any output (ctrl-o opens it); ask mode keeps showing it before you allow it
- studio can show a reply's pictures, sound and video: `GET /api/media?path=` sends a file of the project, told by its bytes (png, jpeg, gif, webp, avif, svg, mp3, wav, m4a, ogg, flac, mp4, webm, mov, up to 32 MB) and nothing else, inside the project and trusted, as `read_file`; `&since=&until=` asks for one only if it was written between two times
- a page whose connection broke picks up where it was: each event on `/api/events` has a number, and one asking from the last it had (`Last-Event-ID`) is sent only what it missed; the first event says `resumed` or `replay` and how many follow. It was sent everything again, up to 2048 events, on every return to the app
- a page opening a chat is sent each finished reply once, whole, and not the pieces it was streamed in before that: three short turns came as 66 events, 56 of them pieces
- front ends get that diff too: on the edit's `tool_end` (`diff`) when it ran unasked, as a question already carried it, never both; studio draws it, hake skips it for now
- tool calls in the XML Qwen3-Coder and Qwen3.5 write (`<tool_call><function=write_file><parameter=path>a.py</parameter>...</function></tool_call>`) run as calls; hako read them as prose and nothing ran. A value's newline after its tag and before its close belong to the format, as the models' own parser has it; a dropped `</parameter>`, or a reply stopped before `</function>`, still makes the call
- a local model whose weights write tool calls as Qwen3.5 does (the engine says so with `hakm MODEL --info`, `tools=qwen-xml`, from engine v0.0.15) gets that model's own chat: its template's tool block and instructions word for word, its past calls back as the XML it writes, results as `<tool_response>`, and the empty think block on turns inside the tool loop. Other weights, and engines from before `--info`, keep the Qwen3 prompt

### changed
- hako's prompt is there before its MCP servers are: it waited for each in turn, ten seconds for one that says nothing. They all start at once behind it, the first turn waits for them (a stop ends the wait), and `:mcp` says which are starting and why one failed. With a local model the prompt still waits, since the model warms up on their tools
- the Mac binary of a release is built by zig on Linux (`tools/macos-zig.sh`), as the engine's is, for the oldest macOS each chip ran: 11 on Apple silicon, 10.15 on an Intel Mac. It asked for the build machine's own
- `hako --serve` carries hako-studio v0.2.6: read aloud by reply, find in chat, code sessions as rows
- no small black square before "worked for": iOS draws that character as an emoji, in studio's chat and wherever a phone shows the session
- the model list always shows at once: a day-old one is fetched again behind it, a provider never listed shows the built-in list while its own is fetched, and hako fetches the current provider's list behind its start, so even the first picker of the day has it (the picker and a provider switch used to wait on the network, up to 8 s); `:models refresh` still asks right away
- a file read and then read again or changed leaves the chat at the next turn, a line in its place: the old copy was wrong and still sent with every call. Three scripted turns of reading a 60 KB file and rewriting it sent 579 KB, now 223 KB. Local engines keep their chat as it was
- `read_file` takes a range, `start` and `end` in line numbers (`offset` and `limit` work too), so a model reads the part of a big file it needs without the shell. A file past the 100 KB cap comes back as its first 20 KB with its length in lines, not its first 100 KB: that read stayed in every later request of the turn, and was rarely the part wanted. In a scripted six-call turn over a 400 KB page, hako sent 169 KB in all where it sent 419 KB
- the bar says how full the context window is (`ctx 34%`), brighter as the fold nears, once there is a chat and where the row has room; its token counts read at a glance (`↑1.2M↓23k`, was `↑1234567↓23456`)
- `run_shell` output past its room keeps the start and the end and says how much of the middle went, where it kept the first 50 KB: the end is where a build's errors and a test run's count are. The room is 30 KB, since the output stays in every later request of the turn

### fixed
- an edit could cut a file short: `edit_file` and `edit_lines` wrote back what they had read, which ended at 4 MB, or at a NUL byte, so one changed line lost the rest of a bigger file. They read all of it now, up to 64 MB, and leave alone a file that is not text; `read_file` says where the text of one ends
- a file whose lines end in `\r\n` keeps them through an edit; a read-only file is not replaced by one; a new file may name folders that are not there yet, which was "outside the project", as any file in a subfolder was on Windows
- in studio's own chats, the browser's and the app's, hako could write a file and not read one: `read_file` said each was missing (since v0.2.4), and the folder's `AGENTS.md` and what hako was told to remember never reached the model. They come through the page's storage now, and the model there is told it has no shell. A subagent, which needs one, is not offered there or on Windows
- `edit_file` takes part of a line: a model that copied half a line exactly was told it was not in the file, and read the file again. Whole lines still go first, and a part found twice is still refused. The diff an edit is asked about with, and the one under it, show the whole lines it touches and how many are around them
- `:models all` lists every model a provider has, and studio's own chats fill their picker from it: they had the first forty. What you look up (`:models`, `:providers`, `:help`, `:session`, `:mcp` and the like) is shown and not kept in the chat, where a page's pickers left dozens of rows
- a chat with one very long row, a big paste or a file written in one call, would not open in studio: a row over 256 KB was cut where a buffer ended, and the page could read none of the chat
- what you type in studio or the editor's pane reaches the model as you typed it: a quote, a backslash and a line break went in with their JSON escapes on (`\"`, `\n`), and the saved chat kept them, so a reopened chat showed them too
- a prompt over 4 KB from a phone sharing a terminal session lost its end without a word, and one over the editor's wire never arrived. All of it goes now, up to 256 KB, and a longer one is answered with what to do instead
- text pasted into the terminal arrives as it was: its line breaks went in as spaces, so a pasted function lost its indentation, and past 4 KB the rest was dropped without a word. Several lines, or a long one, stand in the field as `[pasted #1, 120 lines]` and go whole; backspace takes it away in one key. What you write in your editor (ctrl-g) does the same. A turn that ended in the middle of a paste sent the rest of it off line by line
- a command is shown as it runs, in the question and in the list of calls, on a phone too: it had the escapes of its JSON on (`\"`, `\n`)
- a stop sent by the editor's pane is read while a command or a reply is running, not only between tools, and it ends that turn, not every one after it
- MCP servers, tested end to end for the first time (`make test-pipe`, against a stand-in server): ^C ended the servers along with the turn, gone until `:mcp reload`; a server or tool name with a space, a dot or over 64 characters made the model APIs refuse every request; an answer holding an id of its own was missed, and waited on for a minute; a screenshot went to the model as 300 KB of base64; a call could not be stopped; arguments written over several lines, tools past the first page of a server's list, the words of an error and a ping from the server were lost; and `:mcp reload` while a turn used a server could crash
- the same question to an MCP server between other calls (what is on the page now, after each click) was refused as a loop from the fourth time
- a reply over 4 KB reached studio, the phone and the editor's pane cut: it streamed whole, then the finished message, cut at about 4000 characters, took its place. Every message goes whole now
- a command over 1 KB was asked about on a phone or in the pane with its end left off, and a long diff too: the question carries all of it
- a paragraph taller than the terminal's window showed its first rows twice (from about 330 words in an 80 by 24 window), and one line over 4 KB lost its end, in the chat, in a redraw and in the transcript: every word is there, once
- a local model's MCP tools go in its one list of tools, after hako's own, as Qwen's own chat template lists every tool; they came as a second list under a heading of hako's, after the instructions on how to call. In a folder not yet trusted the prompt says there are no tools, and it no longer lists the MCP ones after saying so: the cloud models are sent none there
- resizing the window while hako replied ate lines of the reply, half of it in a scripted run: output that came between the resize and the redraw took the bar down by a guess of twice its height, not the rows it takes at the new width, and the resize's own erase did not wait for a redraw already under way, which could also leave the bar's top line behind in the chat
- opening the transcript (ctrl-o) while hako replied lost what it wrote meanwhile: the reply kept printing on the transcript's screen, and those lines were gone when it closed, 11 to 14 of 30 for one second of it. The reply waits now and catches up when you close it; resizing the window draws the transcript again, where it closed it
- the end of a reply, a resize or a tool asking to run could go unnoticed until the next key, when its signal landed in the instant between hako looking for one and waiting for a key; the two are one step now
- a resize landing while the bar was being drawn was missed, and the bar stayed at the old width until the next key; with a slow terminal the same moment could cut the input line's redraw short
- a ChatGPT sign-in turn whose model wrote its tool call as text left that call out of the turn's usage: that API takes no stop sequence, so hako hangs up at the call, before the count comes. The call counts at its estimated size now, and the turn's line says ~
- the cost in the bar counts Claude's prompt cache at its own prices: a cache read at a tenth of input, a write at a quarter more. Through a router (Nous, OpenRouter) a cached session read about ten times what it cost, and on an Anthropic key the cache writes were left out

## [v0.4.8] - 2026-12-20

### changed
- `hako --serve` carries one named hako-studio release, taken on purpose with `make studio TAG=v...`, and says which as it starts (`ui  built in, hako-studio v0.2.5`). A build took the page from a studio checkout next door, so every studio edit changed this repo and failed its gate until the page was copied in. `--web <dir>` still serves any page off disk
- the THEMES block is the editor's list taken on purpose (`make themes`): a theme hake has and hako does not is a note in `make test`, not a failure

### added
- `make test-pipe`, in the gate: the `--pipe` wire driven the way hake's Rei pane drives it. hako serves the wire, so a change that breaks the pane fails here; the check lived in hako-edit, whose gate built this repo's working tree to run it
- hako asks the engine which frame wire it speaks (`hakm --version` says `wire 1`; a hakm that names none speaks 1) once per engine, and an engine on another wire is named before anything is sent to it, with which of the two to update. A mismatch read as "no local engine answered" or a garbled reply
- `install.ps1`: hako on Windows in one line (`irm https://mithraeums.github.io/hako.ps1 | iex`), into `%USERPROFILE%\.hako\bin` beside hakm and onto your PATH, checked against the release's sha256. A running `hako.exe` (hake's code pane may have one open) is moved aside, not overwritten. Windows had the release zip only
- `flake.nix`: `nix run github:mithraeums/hako-code`, or `nix profile install`, on Linux and macOS, studio built in and curl on its path
- `tools/apart-test.sh` (in `make test`): the page is a named studio release and that release's bytes, a newer page next door is not built in, and an editor theme change is not a failure
- your lines in the chat stand apart from hako's: a blank line before each, bold, on a band a shade off the terminal's ground across the row. hako asks the terminal its colors once as it starts (most say; one that does not, as Rex, takes the Mac's light or dark look on a Mac, read again as your lines come, so the band turns with a terminal that turns with the Mac; anywhere else it gets no band, since a dark band on a light ground would hide the text), or `term_bg=` in the rc sets it (dark, light, #rrggbb, off). A tool call's name is in bold, its argument not. An answer that comes after the start's short wait is swallowed, not typed into the line

### fixed
- Claude through Nous or OpenRouter was never prompt cached: a router caches only what a request marks, and hako marked nothing on the OpenAI wire, so every tool round paid the whole chat at full input price (one Opus turn of 27 tool calls took 94% of a Nous Plus day). The system prompt and the three newest messages are marked now, Anthropic's four, and `:usage` counts a router's cache reads and writes, so you can see it working
- a resumed chat drew an old sign-in again (its code, "the code is on your clipboard"), an update notice for the hako it had replaced, and a "came from a remote device" line before each line sent from a phone. What `:login`, `:logout`, `:update` and `:usage` say is shown as it happens, here and on a remote device, and not saved with the chat; the log still records which lines came from a remote device, without drawing it
- a resumed chat showed a colored note as `u001b[38;2;...m` text: the chat's log keeps control bytes as `\u` escapes and reading it back dropped the backslash. The same reader takes a model's tool arguments, so a `é` or an emoji sent escaped reached a file as `u00e9`. `\u` escapes now come back as the characters they stand for, an emoji's two halves as one
- a phone in a shared terminal session that asked for another chat or a new one was told "only the desktop terminal can widen what the agent may do", as if it had asked for more power. It is told the chat is shared from its terminal, and that another chat, or a new one, starts there
- a page and the Rei pane got a raw escape byte inside a note (`:color`'s), which is not valid JSON, so the page dropped that event. Color codes are left out of what goes down the wire, and any other control byte goes as a JSON escape
- the Windows release never started on a stock Windows: MinGW's gcc took its threads from `libwinpthread-1.dll`, which Windows does not have, so `hako.exe` died before its first line (`0xC0000135`, nothing printed). Release CI passed because the runner's PATH has Git for Windows' copy of that DLL. It is linked in now (`-static`), `tools/win-dlls.sh` fails a release `.exe` that imports a DLL stock Windows lacks, and the Windows turn in CI runs on stock Windows' PATH
- `hako --update` never got past "could not fetch latest release": GitHub sends its release JSON indented, a space after each colon, and the update looked for `"tag_name":"` with none. It reads the reply the way the bar's update check already did, and updates (hake's agent update runs it too)
- on Windows `hako --update` wrote to a `/tmp` Windows lacks, quoted for a POSIX shell and could not overwrite its own running `.exe`. It hands the release to `install.ps1`, which checks the sha256, moves the running `hako.exe` aside and puts the new one in its folder
- `:remote on` said "can't reach your account right now, still trying" on a single failed try, and never said when the account came back, so the line stayed the last word, and a later outage went unsaid. It waits out a blip (three tries, about three seconds), says "reached your account again" when it does, and tells each outage
- the bar's mode mark drew as two boxes in Windows' console host (cmd and PowerShell before Windows 11), whose Consolas has no ▶. It is `>>` there; Windows Terminal and editors' terminals keep ▶▶
- `hako --update` would replace a copy a package manager put down: pacman's `/usr/bin/hako` (or, with sudo, past it), the read-only Nix store, a Homebrew or winget copy those managers would no longer know. It names the manager and its update command (`brew upgrade hako`) instead, and `:update` says the same
- GPT-6 on an OpenAI key, and Claude or GPT-6 through Nous or OpenRouter, could write only about 4,000 tokens a reply, their thinking included: hako gave the long room (32,000) to names starting `gpt-5` and to Claude on Anthropic's own API, so a long answer stopped short and a file Opus wrote through Nous was split over several rounds, each paying for the chat again. A router's `anthropic/` or `openai/` in front of the name no longer hides the model
- GitHub Models answered nothing: GitHub moved it to `models.github.ai` and its old host is gone. hako talks to the new one, lists models from its catalog (their names carry the maker now, `openai/gpt-4.1-mini`), and a login saved with the old host moves over by itself

## [v0.4.7] - 2026-12-06

### added
- a reply says which provider and model wrote it, in its event and in the chat's log, so a page drawing it later (a reload, a chat opened from the list) shows the logo and name it had then, not the provider on now
- `--serve`: every folder's chats at `/api/sessions?all=1`, each folder by its own path, and `/api/open` opens a folder in one of its chats (studio's view all, every folder)
- the browser build runs a local model when its host holds the engine: a local turn goes to `hakm://serve/<model>` through the page's http in the frames `hakm --serve` reads, and a host that links the engine in answers with its reply; switching to the provider takes the model the host names, and `:pull` and `:models` ask the host too (a name, or a Hugging Face link to an .mlf2). A plain browser tab says no local engine answered

### changed
- a model in the cloud gets up to 100 tool rounds a turn before hako stops to ask for continue (a local model keeps 25, as it can loop); a call repeated with nothing changed still stops the turn at once. `HAKO_MAX_ITERS` sets it, up to 500
- Claude and GPT-5 replies may run longer (32000 tokens, 16000 for Claude without a stream), so a big file goes in one write instead of being split over rounds
- a plan's fullest window is said as it passes 80 and then 90 percent, with when it resets, and a rate limit says when it lifts
- each message hako sends a page says when it was said, so studio can mark a long gap with the time
- Rex, and any terminal that reads OSC 7501: hako says why it waits (the approval or the question it asks), and a turn that failed shows as failed, with its error, instead of done

### fixed
- a local model with a big system prompt in a small window (hako-sho on a phone) folded the chat into a summary on every turn, and a fold makes the engine read the chat again from there: 70 to 90 seconds a turn instead of about 10. After a fold, the next waits until the chat has grown 10 points of the window
- `:remote on`: a request a phone asks again after its connection dropped (studio v0.2.5 does) runs once, so a message or an approval never goes in twice
- a local model stopped answering after a few hundred turns in one session: hako never read what the engine writes to its error output (a line a turn), the pipe filled, and the engine waited on it while hako waited on the engine. It is read every turn now, and an engine that fails shows its last lines, not its first
- a file written whole (write_file on your files, hako's own state and settings) went straight over the old one, so a full disk or a kill in the middle left it cut short. The new bytes go to a temp file beside it, which replaces the old one only once all of it is down; a link stays a link and the file keeps its mode. A chat row cut short by a full disk is taken back, so the next row does not land on its half
- reopening a chat two hakos shared could crash hako when the other hako's reply ended in a bare `- ` or `#` (it read past the end of the text)
- the command menu's redraw check overflowed on longer words (undefined behavior in C)
- studio on a computer, and a phone in a code session, came up empty over the chat hako had picked back up when it started or opened a folder, while the model went on in it; hako now marks where that chat's lines belong and the page draws them there
- a phone in a code session that reconnected after opening a chat from the list (back from sleep, say) showed only what came after; a chat opened with `:resume` is marked too, and what a page replays when it connects again starts there (and starts empty after `:session new`)
- two chats begun in the same second got one id where the process id never changes (the browser build, so studio and the app): a new chat came back as the one open. The id's random half comes from the system now
- a model a sign-in will not serve to hako (Opus 5.5 on a Claude sign-in, which Anthropic keeps to its own Claude Code) showed the provider's raw error and stayed on every list; hako now says so plainly, names the way that works (an API key, or another model), and leaves that model off that sign-in's lists for a few days before asking again. API keys are untouched
- Claude sign-in: a code from an earlier sign-in link (signing in again, or the link opened on another device from a clipboard that had not caught up) was refused with "Code challenge failed"; it goes with its own link's check now, so the code from any of them works
- ChatGPT sign-in: a call GPT wrote as text and closed with `<|tool|>` showed as words and did not run; it runs now
- ChatGPT sign-in: GPT stopped after every step ("now I'll run the tests", then nothing until you said continue), and a reply was cut off at its first tool call. hako gave it tools as text, and GPT, which says what it does next and then calls, ended the reply after the saying. It gets the Responses API's own function calls now, as in OpenAI's Codex: hako runs each call and sends the result back, so a task runs to the end. `:toolmode prose` still gives the text form

## [v0.4.6] - 2026-12-03

### added
- Windows: `:remote on`, as on macOS, Linux and BSD: a phone signed in to studio drives this hako through the relay, answers its approvals, and picks up again when the link comes back
- Windows: the terminal as everywhere else, the bar, keys as they are typed, menus by arrow, color and markdown; ctrl+c stops a turn
- Windows: local models, through `hakm.exe` in `%USERPROFILE%\.hako\bin` (or on PATH), started and spoken to as on the other systems

### changed
- `--serve`: the studio page inside hako is gzipped once at build time and sent as it is, so hako is about a fifth smaller; a client that does not take gzip gets a 406 that says so (curl: `--compressed`)
- with no engine installed, a local model's error gives the one-line installer (`curl -fsSL https://mithraeums.github.io/hakm.sh | sh`) instead of a source build
- stopping a local model keeps the engine running (engine v0.0.11 or later): it ends the reply and keeps the chat it had already read, so the next turn starts in seconds instead of reading the whole chat again; an older engine restarts as before
- a local model that loops on the same text keeps one copy of it in the chat (engine v0.0.11 or later), with a note under the reply

### fixed
- Windows: no request reached a provider on a stock install; curl went through cmd.exe in another shell's quoting and wrote its files to a `/tmp` Windows does not have. curl is started directly now, its files in Windows' own temp folder
- Windows: trust could not be granted in any folder ("could not grant"); a project's state folder kept the `C:\` of its path
- Windows: no color, no bar, no menus; the console was never told to draw escape codes, so hako ran in a bare line mode
- Windows: nothing under `~` was found (the rc, chats, logins, trust), since Windows sets no `HOME`; the profile folder stands in for it
- `:remote on`: when hako's link to the relay dropped and came back, the phone's session went quiet without a word, and a phone mid-turn stayed "working" and queued everything typed; hako tells each phone to connect again once the link is back, and the page picks up where it left off, the end of the turn included
- the Windows build warned about an unused variable
- stopping a local model's turn said "interrupted" twice; once now
- a ctrl+c at an empty prompt cancelled the next message before it started; it cancels nothing now
- studio (embedded in `--serve`): read aloud on an iPhone speaks at the first tap, and a reply streaming in wears its hako's name from the start

## [v0.4.5] - 2026-11-30

### changed
- studio (embedded in `--serve`): on a phone the header and the bar along the bottom float as pills, the composer is a raised block, and the menu pushes the page aside
- studio (embedded in `--serve`): a chat on a phone reads like a messenger, the device's own sans and your lines as bubbles; the bar and pills step aside for the keyboard on iOS 26, and the composer no longer jumps as it opens

### fixed
- `:remote on`: a page's first look at a chat showed nothing of what was said before remote was turned on (at the desk, or a chat resumed at start) until something new was sent; the chat so far goes to the page now, your lines and the replies, and a turn still running is left to finish

## [v0.4.4] - 2026-11-24

### added
- who is talking, on a chat with other hakos: a reply opens with its hako's name, each name in one of the terminal's own six colors (picked by the name, so it reads the same in every pane); another hako's answer wears the reply mark `◆` and a line it was asked the asking mark `›`, both in its color, its lines hanging under the name. alone on a chat, nothing changes
- studio (embedded in `--serve`): each reply wears its provider's logo, in the theme's color
- plan usage, as each provider reports it: a Claude or ChatGPT plan's 5 hour and weekly windows, Copilot's premium requests, an API key's rate ceilings, an OpenRouter or DeepSeek balance. read from the headers every reply carries, and from the provider's usage endpoint where one exists (`:usage`, then now and then for a provider whose replies say nothing). `:usage` lists every window with when it resets; the headline is the fullest, so the week leads when it is nearly gone and the 5 hours otherwise
- `:usage bar` (or `usage_bar=1` in the rc) puts that headline in the bar, `5h 31%`, and in hake's Rei header; off by default in the terminal
- `--pipe` and `--serve`: `init`, `state` and `/api/state` carry `limits`, and a `limits` event follows each call that moved them; `:usage ask` asks now and answers in one line
- studio (embedded in `--serve`): a tab bar along the bottom on a phone (new, recents, files, you), and a solid menu drawer; settings in three tabs, themes as a grid of previews

### changed
- `:remote on` stays on until `:remote off` or the terminal closes; it went off after two hours with no request from a device, an open page not counting, and a phone often checks in later than that. `hako --serve --token` (this network, nobody at the desk) still stops after two hours. `remote_idle=<minutes>` in the rc sets either (0 = never; a project's own `.hakorc` cannot), and `HAKO_REMOTE_IDLE` still wins

### fixed
- `:remote on`: a key login sent from the phone (`:login nous-api`, any pasted key or sign-in code) asked for the key on this computer's keyboard, so the phone never got a box and the login waited for good. the device that sent it is asked now, hidden, and gets the key's address instead of a browser opening on the desk; this computer's clipboard is never offered to it, and the ask gives up after five minutes
- `:remote on`: a sign-in started from the phone (`:login nous`, `copilot`, `chatgpt` and the other browser or device-code sign-ins) opened the browser on this computer and copied its code to this computer's clipboard; the phone gets the link and the code instead, and nothing happens at the desk. openrouter's browser sign-in, which returns to this computer, goes straight to a pasted key from the phone
- `:remote on`: a key typed into the phone's box after the ask had given up was kept in memory until the next ask; an answer with nothing asking is dropped now
- the input row stood empty for a moment after a line was sent (the bar was drawn before the field's prompt); the bar draws the prompt itself
- `grep` given one file as its path (`adventure/room.c`) searches that file; it said "not a directory", and a small model asked the same way again
- three `-Wformat-truncation` warnings in a gcc build at `-O0` (iSh, Alpine): a chat id copied after its length was checked, and a notice of who came onto a chat sized for the longest names
- a turn ended without a word when the model asked for a call it had already made that turn: reading a file again after editing it, or running the tests again after changing them. a call after a write, an edit, a shell command or a subagent is a new one now; a reply that only repeats a call gets the repeat notice and a chance to answer it, and a model that keeps at it is stopped with a line that says so
- a subagent that stopped on a call that never ran handed back that raw call as its answer, and the asking model told you nothing had changed after it had edited four files; it says the subagent stopped mid-task and may already have changed files
- over a Claude or ChatGPT sign-in, the start of a tool call (`<t`) reached a linked phone or `--serve` page as a reply row of its own before the call was recognized; the stream holds back what may still become a tag, as the local engine's already did
- `:remote on` with two hakos on a chat: an `@name` line from the phone left the page saying "thinking" with a stop button until some later turn ended (the line was echoed as a turn and never got its end)
- `:remote on` with two hakos on a chat: each row the other hako wrote reached the phone twice, as its own row and as this terminal's short note of it ("gpt was asked: ...", "gpt: ...")
- a chat renamed or recolored on one hako (or from the phone) kept its old name on the other hakos on it, in their bar and on their linked pages
- ctrl+c (or `:q`) while a local model was still thinking logged "hakm engine unavailable" as an error; it says the turn was interrupted

## [v0.4.3] - 2026-11-19

### added
- steering: a line a device sends while a turn runs (`POST /api/steer`, cap `steer`) goes into that turn after its current tool round, as yours, in the same user message as the tool results so no provider sees two user turns in a row. one the turn never reached becomes the next prompt; a line for another hako (`@name`) goes there
- the terminal steers too: ctrl-t while a turn runs puts the line into that turn (enter still queues it for after), and what no tool round took runs next
- `--pipe` (hake's Rei pane): `steer` lines, read at each tool round and while an approval waits; a `stop` is read mid-turn; a prompt sent while an approval waited is kept for after the turn (it was dropped)
- `:say` reaches a linked page as a `chat` message, from this hako or another on the chat
- a page on a chat of several hakos can tell them apart: a reply's `message` says which hako gave it (`by`), another hako's line reaches a linked page whole with `by` and `to`, and `/api/state` says how many pages are open (`watching`)

### fixed
- `:mode` from a device (studio, `:remote`) while a turn runs takes at once; it waited in the queue until the turn ended, so switching to auto meant approving every call it was meant to skip. auto also allows the call waiting
- a chat could get stuck for good: a small model's tool call with a shell command for its name, or arguments that were not JSON, went back to the provider on every request after it, and the provider refused each one (`Invalid function arguments`). the kept turn is rebuilt from what parsed: a bad name goes back as `unknown_tool`, bad arguments as `{}`
- a local model's tool call began on screen as text: its first token (`<to`) reached a studio page as reply text, and flickered in the terminal, until the call showed. the start of a tag is held back until it is known
- a tool call with no id ran twice (the scan also matched `"type":"function"`)
- a tool's output that is not UTF-8 (a program printing garbage memory) comes back with `?` for those bytes; they went raw into the chat log and the request
- the tool loop cap notice says how many rounds ran, that `continue` picks it up, and that `HAKO_MAX_ITERS` raises it
- a small model could overwrite a file with one line, `(wrote 1767 bytes to main.c)`: the stand-in hako keeps for an old write's text, copied back as the new text. write_file and the edit tools refuse that now, nothing is written, and the model is told to send the real text
- `--pipe` (hake's Rei pane): `:login <provider>` took the pane's next JSON line as the key and printed its prompt raw onto the wire; it asks with an `input_request` now (hidden) and takes the `answer`, or a `prompt` from an older pane
- studio (embedded in `--serve`): a message typed while a turn runs is queued and sent when it ends, or sent now into the running turn; a turn's tool calls fold into one row; who is on the chat; backgrounds and paper grain
- studio (embedded in `--serve`): a long chat follows each reply to its end again, and a reconnect opens it at its end

## [v0.4.2] - 2026-11-13

### fixed
- v0.4.1 had no FreeBSD release: its build runs the tests as root, and root reads a key file set to 0000, so the test of a key out of reach failed there. that test is skipped as root (every other run still checks it), and the FreeBSD build is back

## [v0.4.1] - 2026-11-13

### added
- in Rex the pane shows hako working, waiting on you (an approval or a question) or done, from the same terminal report Claude Code sends (OSC 7501). sent only where the terminal is known to read it (`TERM_PROGRAM=rex`, or `TERM=xterm-rex` over ssh), since some terminals print an unknown report as junk; `HAKO_STATUS=1` or `0` forces it

### changed
- `~/.hako/credentials` is sealed now (XChaCha20-Poly1305) with a random key kept apart from it: in the login keychain on a Mac, through `/usr/bin/security` with the key on its stdin, never in an argument; elsewhere in `~/.hako/credentials.key` (0600). it was obfuscated before, and anyone with the file could read every sign-in. an older file moves over at the next start with its logins. a key that is there but out of reach (a locked keychain) is never taken for no key: nothing is read as empty and nothing is saved over the file, and hako says so once. an older hako that moved the sealed file aside gets its logins merged back. the keychain is used only for the account's own home, so a test or sandbox `HOME` never touches it (`HAKO_KEYSTORE=file` keeps the key in the file anywhere)

### fixed
- every redraw reaches the screen as one frame (synchronized output, the cursor hidden while it moves): a menu key, a spinner tick and each streamed chunk painted in steps, a bar erased then drawn again and a cursor that hopped up and back, which a terminal with a cursor trail (Rex) drew every time. a terminal without it ignores it. no frame stays open while hako waits for a key
- a question from the model (ask_user) could hang: its menu and the line field both read the keyboard, and the enter often went to the field. it takes the keyboard the way an approval does
- signed in with ChatGPT, every turn failed: the default `gpt-5.5` left ChatGPT sign-in on 2026-10-14. the default is `gpt-6-luna`, which every plan has, and `:models` lists the newer ones (`gpt-6.1-sol`) where the plan has them. the ChatGPT list keeps Codex's order, and what Codex's own picker hides (a review model, `gpt-reserve`) is still offered, after the rest, and a model list with spaces around its colons is read (one was only ever shown from the built-in list)
- the built-in defaults had gone stale with their providers: Claude Haiku 5.5 for Anthropic (Haiku 4.5 before), GPT-6 Luna for OpenAI (gpt-4o-mini, being retired), Gemini 3.8 Flash (2.5 Flash stops 2026-12-01), `openai/gpt-oss-120b` on Groq and `gpt-oss-120b` on Cerebras (their Llama models left the public tiers), `deepseek-flash` (`deepseek-chat` is retired), `grok-4.7` (`grok-2` is gone), `mistral-medium-latest`. the lists `:models` falls back on, the prices `:usage` counts with and the context sizes moved with them (Haiku 5.5, GPT-6, Grok 4 and DeepSeek V4 are 1M)
- a default a provider retires later no longer falls to whatever its list names first (often its dearest model): hako takes the newest of the same kind from the provider's own list, so a gone `claude-haiku-4-5` becomes the newest Haiku
- OpenAI's API turned away every request to its reasoning models (gpt-5 on, GPT-6) for `max_tokens`: hako sends `max_completion_tokens` there; other OpenAI-shaped hosts keep `max_tokens`
- a second hako in a folder said it started its own chat, then asked which session to use, under a banner that said resumed: it starts its own before the banner (which says new), says `:join <name>` puts it on the other's, and asks nothing more
- `:resume` and `:join` said "resumed" three times: it was logged into the chat it switched to before that chat was read, and shown again from it
- a hako coming onto the chat, leaving it, or renamed by a model switch went unsaid, so `@sho2` stopped working with no word of why: each is said, as it happens, even at an idle prompt
- another hako's answers showed their markdown as marks (``* `alpha.txt` ``): they read as words, with dots for bullets; its model still hears them as written
- with two hakos in a folder, one switching provider or model changed the other's next start (a local-model pane came back as claude): while another hako works in the folder, a switch is this hako's alone and says so, and the folder keeps the provider and model it had
- `:provider` to one you are not signed in to said nothing until the next turn failed: it says `:login <provider>` then. the turn's error said `/login`; hako's commands start with `:`
- what another hako on the chat said showed only after this hako's own turn ended, so a long turn hid it for minutes: it shows as it is said, between this one's lines (a streamed line is never split), and what is being typed stays in the field
- a model could not talk to another hako on the chat: asked to say hello to sho, claude answered "Hello, hako!" to its own person, and sho never ran. each model is told who else is on the chat, and a line of its reply that starts with `@name` is sent to that hako, which answers in its own turn; after three models in a row it stays put, for a person to go on. the one it was for gets it once, as a line, not again in what it is shown
- a local model answered a question about what another hako said with a greeting, after hako ran `list_dir` on its own: the other hako's tool calls (a `<write_file>`) were passed along as its words, and the check for a task read them as part of the line asked. another hako's tool calls are its own now, and the checks read only the line asked
- `:join` takes a chat's name (`:join chat a`, quotes or not, any case) as well as a hako's name or the chat's id; once joined, a bare `:join` says who is on the chat instead of "no other hako is on a chat in this folder"
- every line on a shared chat was logged two or three times: each hako wrote its own copy of what it showed of the other's rows, and a resumed chat or a linked device showed them all. what a hako shows of another's rows is no longer logged again
- a hako that joined a chat, or restarted on one, took the other model's turns as its own: resume did not look at who wrote a row. on a shared chat (a join row marks it) the other hakos' lines are shown as theirs and reach this model as notes; their tool calls and notices stay theirs. a chat one hako had alone, models switched or not, comes back as before
- a hako joining a chat took its new name only after it read the chat, so with two of one family (both `claude`) it read the other's turns as its own: it takes its name on the chat first (`claude2`)
- a refused sign-in refresh said "refresh failed" four times a turn and asked the server again each time: it is said once, with the server's reason (for Claude, ChatGPT and Nous: "sign-in expired (Refresh token expired); run :login anthropic again"), and that token is not tried again until a new sign-in
- switching from Nous or OpenRouter to Anthropic (or another vendor's own API) kept the router's model id (`anthropic/claude-haiku-5.5`), which that API does not know: a vendor's own provider takes only its own ids, so the switch picks one
- `~/.hako` is this user's alone (0700): chats and typed history were 0644 under a 0755 folder, so anyone on the machine could read them. hako tightens an existing folder at start
- a sign-in's PKCE verifier left behind by a login that never finished (it sat in `~/.hako/oauth-pending`) is dropped after 15 minutes instead of being used
- a `~/.hakorc` that holds `ai_api_key` and that other users can read is said at start, with the `chmod 600` that fixes it; the key is not printed
- a turn whose sign-in has ended no longer asks the provider again with the dead token: it says `:login <provider>` signs in again, and a server that cannot be reached is not taken for an ended sign-in
- ChatGPT's usage limit says when it resets: "The usage limit has been reached (resets in 3h 12m)"
- a second hako's own chat, never used, left a chat of notices behind on every start; the chat list (the start picker, `:resume`, studio) leaves out a chat with nothing but notices

## [v0.4.0] - 2026-11-11

### changed
- `--serve` carries studio's phone fixes: taps instead of hovers on a touch screen, and sheets kept above the keyboard
- `--serve` carries studio's home-screen fix: the app reaches the bottom of the screen on iOS 26
- `--serve` carries studio's tidier menu (a folder holds its chats) and the home-screen icon that survives a tinted home screen

### added
- several hakos on one session, each with its own model: each knows the others are there (`:agents`), and each is named for its model (claude, gpt, sho, numbered when two match). a second hako in a folder starts its own chat and says so; `:join` puts it on the other's chat, so two share one only when asked
- `GET /api/agents` lists the hakos on the session (caps `agents`), for studio
- memory notes say which hako (and model) saved them, and a note one hako saves reaches the others' next turn
- a hako never writes over a file that changed since it read it: a whole-file write or a line-number edit made from a stale read is refused and the model reads it again (an exact-snippet edit still goes through). the check and the write happen under one lock on the folder, so two hakos never write at once
- `delegate`: a model hands a self-contained subtask to a subagent, a fresh hako on this folder with its own chat, and gets its answer back. it reads only unless you are in auto mode, cannot start another, stops after 10 minutes (`HAKO_SUB_SECS`) or at ctrl-c, and never changes the folder's saved state, its model included. a model that names a hako where a model goes (seen with a real one: `claude2`) gets its own model for the subagent instead of an error
- `:say <text>`: a line for the people on the chat; no model is sent it or answers it
- a linked device cannot `:join` the terminal's chat to another one
- ctrl-c stops a running `run_shell` command at once (and a subagent, which runs the same way): it ran on to its deadline
- `@name <text>` sends a line to another hako on the session, and `@` completes only the ones that are live; the answer shows where it was asked. a line without `@` goes to this hako's own model, or wherever `:route <name>` points it (so several people can share one model); `:as <name>` renames this one
- each model hears what the others said since its last turn, and every row of the session log says which hako wrote it and who a line was for
- hako.wasm holds up to 8 remote sessions at once (`hkw_use`, `hkw_drop`), so a studio window keeps every code session it opened connected; a page that never picks one has slot 0, as before
- `:mode auto` works with remote on, from any linked device: it is said in the terminal, logged, never saved, and ends when remote turns off

### fixed
- `:remote on` opens its own relay stream: two hakos in one folder, or on one computer, no longer take turns, and each browser window holds its own session with it (needs the relay from the same release)
- while `:remote on` shares the terminal's chat, a linked device cannot switch it to another, start a new one or clear the past ones: tapping an old chat on a phone used to switch the terminal
- one hako no longer logs another out, for any provider: a save rewrote the whole credentials file from that hako's own copy, so a login made elsewhere was lost; a save now merges with the file under a lock, and the write is whole or not at all
- a login, a logout or a rotated token from another hako applies to a running one at its next turn, without a restart
- refresh tokens rotate, so two hakos could spend one and end the sign-in (Nous revokes it on a reuse): one refreshes at a time, and the other takes the new token
- a usage limit or an outage no longer spends a refresh: every failed call did, one rotating token per error
- a key from the environment is for that run: it went to disk with a blank refresh, ending a saved sign-in for that provider
- a changed host name no longer loses every login: it was part of the file's key, and a laptop's can change with the network, so the file read as noise and the next save replaced it. the file is now `HAKOCREDv2`, without the host name; a `CLAWCREDv1` file is read and moved, and one this build cannot read is kept as `credentials.unreadable`
- a refresh that cannot reach the server says so instead of "sign-in expired"
- a resumed chat keeps its opening request and a digest of what the last 40 rows leave out: it used to send only those rows, and a model asked about the start of the chat made things up. a fold now logs its digest, so it survives a kill
- the digest tells the model what it does not have is unknown, to say so and not guess
- rows in a session log land whole when two hakos share it
- a turn could hang for good after a process started during a model stream, such as `:remote on` in the middle of a turn: that process kept the stream's pipe open, so curl never saw hako hang up at a tool call
- `:remote` says it is waiting for the link instead of "can't reach your account"
- `:remote on` no longer makes a new key for the folder on every failed bind: a rate limit, an expired token or a gateway error each left the old key bound, and the account filled up with dead devices. only a real refusal does now, and a full account says so
- a long tool turn on a cloud provider now folds as it goes: it could not fold until the next prompt, because it looked for a plain message in the tail
- a second fold no longer loses the first one's digest; the digest keeps what you said first, then the newest lines, and counts every message ever folded
- a digest names native tool calls instead of quoting their JSON, and its size follows the context window (24 to 200 lines)
- a provider's "prompt is too long" folds the chat and asks again, once a turn, instead of ending the turn in an error
- a local engine out of room no longer drops the first message, the one that states the goal
- `:remote on` in a second hako no longer fails with "could not listen on port 8787" when another hako has it: the relay does not care which port, so it takes a free one (`:remote on <port>` still means that port), and the raw bind error stays out of the chat
- a command refused from a remote device (`:auto`, a bare menu like `:model`) now ends with a done, so the studio stops saying thinking; it spun on forever
- `:remote off` no longer freezes the terminal while the relay is slow to answer: it waited out the sign-in's curl calls (up to 15 s each), now it ends them
- the pty tests no longer reach the live relay (`HAKO_RELAY_URL` points nowhere), which made them slow and flaky on a slow network

## [v0.3.3] - 2026-11-04

v0.3.1 as built: the release builds of v0.3.1 and v0.3.2 failed their Linux test, so neither has binaries

### fixed
- `make test-serve` put its 70 test chats in the first project folder by name; on CI that is the folder hako was started from, not its `--dir`, so the list came back empty. it picks the `--dir` folder's now (checked as a non-root user on Ubuntu 26.04, amd64 and arm64)

## [v0.3.2] - 2026-11-04

not released: its Linux release test failed (see v0.3.3)

### fixed
- `make test-serve` dated its 70 test chats with minutes up to 69; macOS rolls 12:65 over to 13:05, GNU `touch` refuses it, so the Linux release test failed. the dates are real minutes now (checked in Debian, amd64 and arm64)

## [v0.3.1] - 2026-11-04

### added
- **`:remote`** shows it all in one place: on or off, your account's phones and browsers (which are here now, which are online), and a pick to turn it on or off or show a QR code for a phone
- `:remote pair`'s code opens this session on the phone that scans it, signing in there if it asks; a browser that already holds your account key goes straight in and leaves the code unused
- a chat can be pinned or archived: `POST /api/session/mark` (`<id>\n<pinned|archived|>`) keeps it in a `.mark` beside the chat, `/api/sessions` lists it as `mark`, and delete takes it along, so every device on that computer sees the same pins (cap `mark`)

### changed
- `:remote on` says where the phone finds it and how to end it, in two lines; this computer's own address (`?t=`) moved to `:help remote`
- linking a computer and `:remote pair` work like a sign-in: the page opens here, or a link to open on another device; the QR code only shows when you ask for it in `:remote`
- the link and pair codes are shorter (base64url and a 128-bit secret, 102 and 81 characters, were 165 and 133), so the link fits one line from about 110 columns and the QR code is version 6 or 5 (41 or 37 modules, was 53 or 49). the studio still reads the old ones

### fixed
- slimming an earlier write in the model's context could read past the end of a tool call cut after an escaped backslash, and write past its buffer (found by `make fuzz`); it stops at the end of the text now
- the prompt told the model never to use an absolute path, so a model refused even a `run_shell` command outside the project (seen on iSh); for a cloud model the rule now binds the file tools, which still refuse anything outside the project, and lets `run_shell` name a path when you ask. the local model keeps the strict rule: hako-sho scored 24/43 with either new wording, 26 with the old
- an indented line whose first word is longer than the terminal (a link) wrapped after the indent, leaving an empty row above it
- `/api/sessions` listed whichever 64 chats came off the disk first, and the resume picker whichever 16; both show the newest now, newest first (the studio's list goes to 256)
- gcc warned `-Wformat-truncation` building the default (`-O0`) binary, seen on iSh: the bar's remote/update marks, the history path fallback, skill menu lines, a session title and two local-model notices now clip on purpose. `make win-check` compiles at `-O0` and `-O2` with `-Werror`, so a gcc warning fails the gate (it only built at `-O2` and never failed on one)
- `install.sh` installed an unverified binary when a release had no `.sha256` sidecar or no sha256 tool was found; it stops now (`VERIFY=0` still skips the check on purpose)
- macOS release tarballs could carry AppleDouble `._hako` files; the release workflow sets `COPYFILE_DISABLE`
- the readme said hako talks to thirteen providers; it is fourteen (Nous Portal), as the badge says
- `hako --serve` sent the page hako's own theme in its first (init) event and the studio's in state, so whichever came last won; init now sends the studio's too
- with no theme in the rc, the studio is told none and draws its own default (mithraeum), instead of being told `terminal`

## [v0.3.0] - 2026-10-29

### added
- **one rc for the whole suite**: the first that exists of `$HAKORC`, `~/.hakorc` and `~/.config/hako/hakorc`, then the project's own `.hakorc` once the folder is trusted. `code.<key>` is hako's own and beats `<key>`; a project rc may not set `ai_api_key`, `ai_endpoint`, `ai_auto_approve`, `editor` or a `*_cmd` (named once if it tries). `HAKORC` is passed on, so ctrl+g's editor and the studio read the same file
- custom themes in the rc: `theme.<name>.base=<preset>` plus any slot as `#rrggbb`, `ansi0`-`ansi15` or `default`; they show in the picker after the presets
- **a command menu**: typing `:` or `/` opens a list under the line, inside the bar (↑/↓, tab takes it, enter on a prefix runs it, esc closes only the menu). it works mid-turn, steps aside under 12 rows and drops to names under 50 columns
- `:` runs hako, `/` drives the model (`/compact`, `/retry`), and every installed skill is `/<skill> [text]`: on as a mode, the text sent. the wrong prefix still works, and an unknown command says what it probably meant
- the command table goes out as `commands` in the `--pipe` init and in `/api/state`, so the editor's Rei pane and the studio draw the same menu
- **`:voice [on|off]`**: each finished reply read aloud (macOS `say`, `spd-say`, `espeak-ng`, `espeak`, Windows speech; `voice_cmd` for your own), markdown stripped, code skipped. esc, ^C or the next turn stops it. under `--serve` and `:remote` the browser speaks instead. bare `:voice` reads the last reply
- the bar says `update <version>` when a newer release is out (checked once a day in the background, cached, `update_check=0` turns it off) and **`:update`** says how
- the bar says `remote` (and how many devices) while `:remote on`, at the right end, where it outlasts the token count on a narrow screen
- state for the front ends: `session_name`, `theme` (`?for=studio` gets `studio.theme`), `theme_slots` for a custom theme, `mode`, `shared` (`:remote on`), `voice`, `voice_rate`, `update`; `mtime` on `/api/dirs` files; `/api/sessions` titles prefer the `:name`
- `POST /api/cmd`: a menu's command (`:name`, `:mode`, `:session new`) runs and updates state without a line in the chat
- skills are also read from `./.agents/skills` and `~/.agents/skills` (where Codex, OpenCode, Cursor and Copilot look); a skill in two places loads once, the nearest winning

### changed
- the `mithraeum` and `washi` themes print in one ink like the rest of the suite: bone on near-black and sumi on paper, faint tints for syntax and tools, errors still red (every color at least 4.5:1); no blue
- the icon is one ink on one ground, like the rest of the suite: sumi on washi (the windows `.exe` and the studio inside `--serve` carry it)
- the default theme is `terminal`: your profile's own colors, nothing of ours. a picked theme is written to the rc, in place, and no longer saved per project (an old `theme=` in project state is ignored, so the rc always wins)
- the session name chip rides the bar's top rule without `[ ]` around it
- `:help` is generated from the command table, one row per command; a pane gets it as one message. `:help remote` has the whole remote story
- `:remote on` says it in two lines (where to open it, and that every tool asks there); bare `:remote` in three
- `:name` while `:remote on` and linked puts the chat's name in the account's session list, sealed under your account key like the rest of the entry

### fixed
- `write_file` says where it wrote relative to the project (`wrote 377 bytes to hello.py`); the whole absolute path was cut at 120 to 150 characters, so in a deep folder (an iCloud project) the model and the screen saw a wrong, truncated name
- a local model that repeated a tool's `<observation>` back had it printed in the chat as raw text; the line is held back and the reply shown without it (pinned in `make test-tty`)
- **a picker on a small window stacked copies of itself down the screen** (and redrew endlessly on iSh): the box plus the bar under it was taller than the window. the list now scrolls inside a box that fits, the bar steps aside when it would not, a window too small for any box gets a one-line chooser, and a resize lays it out again instead of closing it
- the model's context stays lean: a `write_file` or `edit_*` body from an earlier turn is sent as `(wrote N bytes to path)`, not the whole file again on every request (a 4 KB write: 6,607 to 1,195 bytes of messages three turns later)
- a resumed chat counted notices against its 40-message window, so a session full of them reached the model with a turn or two of context; the window now counts only what the model reads
- a command typed mid-turn that changes the conversation (`/retry`, `:clear`, `:model`, `:use`) raced the running turn (`/retry` started a second worker); it now runs as soon as the turn ends
- a bare esc waited for the next key and swallowed it
- `read_skill` only found skills in `~/.hako/skills`, so a summarized skill from `.claude/skills` could never be opened; `:use` and `:skills` saw only that folder too
- `make test` and friends take `TMP=<dir>` for their binaries; tests never ask GitHub for a release

### security
- a phone on `:remote` could set `:editor` to any command and then run `:e`, which ran it on the computer without asking; both are refused from a phone now, like `:auto` and `:trust`
- a project `.hakorc` cannot switch `ai_provider` when the global rc holds an `ai_api_key` (the key would go along to that provider)
- skill names and descriptions from a cloned repo's skill folders lose control bytes before they reach the command menu

## [v0.2.10] - 2026-10-28

### added
- **images**: ctrl+v puts the clipboard's image in the line as `[image #1]` (macOS; Linux reads it with wl-paste or xclip), and a dragged or typed image path (absolute, `~/`, or `@relative`) becomes one when you send. the model sees the image with your words: Anthropic, OpenAI and every compatible host (Gemini, Copilot, OpenRouter...), a ChatGPT sign-in and ollama. the local engine cannot see images yet and says so, and the turn runs on the words
- images are kept per session in `~/.hako/projects/<folder>/images/`, never in the project, so a resumed chat still has them. the newest 6 go with each request. over 3.7 MB, macOS shrinks one to 1568 px (what providers scale to anyway); elsewhere it is refused with its size
- `POST /api/image` for `--serve` and `:remote`: raw image bytes in, `[image #N]` back, so studio can paste, drop or pick one. `/api/state` lists the `image` capability

### fixed
- **trusting a folder mid-session did not reach the model**: `:trust` and the startup "grant trust?" wrote the trust file, but the system prompt was already built for an untrusted folder and was never rebuilt, so the model kept saying it had no tools and asked for `:trust` again for the rest of the session. the same stale prompt followed a shift+tab mode change. every turn now picks up a prompt that something marked stale
- an untrusted folder's note to the model says to run `:trust` in the terminal where hako runs, since a phone or browser cannot grant it
- "remote: a device on your account connected" printed again every time a phone or browser reconnected (a phone waking up, hako's own relay link dropping). each device is announced once per `:remote on`

### changed
- the studio inside `--serve` and `:remote` is v0.0.9

## [v0.2.9] - 2026-10-27

### added
- **`:remote pair`**: a device that signed in without a passkey that unlocks your account (an emailed code, a browser without passkey prf) could see code sessions but never open one. `:remote pair` draws a QR code in the terminal; scan it on that device, sign in, and this session hands it your account key, sealed under a secret that only the code carries, so the relay passing it along cannot open it. one use, ten minutes, never logged and never shown on an attached device
- the studio page draws its own pair code with this QR encoder and seals its browser's name under the account key (`hkw_qr`, `hkw_name_seal` in the wasm build), so one browser can add another
- `:remote on`'s link step shows a QR code beside the link: scan it with a phone signed in to hako and the computer is linked, no browser needed here. so it works over ssh, on iSh, on a server

### fixed
- a sign-in link (`:login`, `:remote on`) opened a browser over ssh too, on the far computer's screen, and on Linux with no display `xdg-open` could start a text browser in this terminal. it opens one only where there is a screen; the link is printed either way
- a QR code too wide for the terminal wrapped into noise; it says to widen the terminal instead
- the studio built into `--serve` / `:remote` is v0.0.8

## [v0.2.8] - 2026-10-25

### added
- **nous portal**: `:login nous` signs in with your Nous account in the browser (a device code, like `:login chatgpt`), using Hermes's public client id the way `:login chatgpt` uses Codex's (`HAKO_NOUS_CLIENT_ID` swaps it); `:login nous-api` pastes a key from portal.nousresearch.com instead. openai-compatible, so streaming and tools work as they do for openrouter; the model list is public, so `:models` fills before sign-in. default model `anthropic/claude-haiku-5.5`, `:model` picks any other

### fixed
- **groq answered every turn with an error**: its endpoint ends in `/openai`, and a rule meant for gemini's `/v1beta/openai` dropped the `/v1`, so requests went to a route groq does not have
- a provider's error (a bad key, no credits) was kept as the model's answer: it went into the chat as an assistant line, into the session log, and `-p --output-format json` reported `"ok":true`. it is an error line now, named by provider, and `ok` is false
- pasting a key with `:login` after a browser sign-in (chatgpt, claude, copilot) kept that sign-in, so the key went down the old route: a nous key after chatgpt hit `/responses` and got `404 Not Found`, and the key was never filed under the new provider; a pasted key now replaces the sign-in
- an openai-compatible provider with no model set sent `gpt-4o-mini` whatever the provider was; it now sends that provider's own default
- `:remote on` went quiet after about a minute: the proxy in front of the relay drops an upload with nothing on it for 60 s, so the phone found the session but the computer's replies vanished ("that computer is not answering"). the upload now answers every relay keepalive (one byte every 25 s)
- a dead upload is noticed on the next keepalive and the link reconnects, instead of staying half connected
- the studio built into `--serve` / `:remote` is v0.0.7

### security
- keys and sign-in tokens were on curl's command line, where any user on the same machine could read them with `ps` while a request ran. every header now goes to curl in a file only you can read (`-H @file`, mode 0600, deleted after the request); the model-list requests go the same way, and the gemini key moved out of the url into a header

## [v0.2.7] - 2026-10-23

### fixed
- the studio built into `--serve` / `:remote` is v0.0.6: a home-screen app on iOS no longer leaves a strip under the composer
- the README said 400 KB; a release binary is ~650 KB with the browser UI inside (linux x86_64: 669,312 bytes)

## [v0.2.6] - 2026-10-23

### changed
- **`:remote` is the relay only, tailscale is gone.** `:remote on` always goes through your account (invite beta) and links this computer the first time; bare `:remote` explains that and the headless way on the same wifi (`hako --serve --lan --token`). the tailscale identity login (`Tailscale-User-Login`) went with it, so from another device the token is the only way into `--serve`
- **a device connecting is said once, at the desk only.** it used to land in the chat and the session log on every reconnect (a phone coming back to the page); now it shows in the terminal the first time each device connects per `:remote on`, and never reaches a device or the log
- **signing in without a browser next to you (iSh, a server) is less fiddly.** the Claude sign-in link, and the ChatGPT / Copilot / GitHub Models device code, go on your clipboard (`/dev/clipboard` on iSh, pbcopy on macOS), so nothing has to be selected out of a wrapped, indented line. a pasted code or key loses any whitespace it picked up, and enter on an empty prompt takes the clipboard (only something token-shaped: one word, 20+ characters, not a link). device sign-ins say they are asking OpenAI or GitHub before the request, so a slow network is not silence

### fixed
- the `--serve` / `:remote` listener and its connections are close-on-exec: a curl hako started (every relay request) inherited the listening socket and could keep the port after hako quit

### added
- `POST /api/theme <name>` (and a `theme` pipe message): a front end's settings pick, applied and saved with nothing in the chat. the studio uses it; a typed `:theme <name>` still answers

## [v0.2.5] - 2026-10-22

### added
- **sign in with ChatGPT.** `:login chatgpt` (also `codex`, in the first-run picker and the studio's provider list) uses your ChatGPT account (free works too) instead of an API key, the same way `:login anthropic` uses a Claude plan. OpenAI's device sign-in: open the link, type the code, done; nothing to paste, so it works on iSh and a phone. tokens refresh on their own. the model list comes from your plan's own catalog (`:models refresh`). hako names itself to OpenAI (`originator: hako`) instead of posing as the Codex CLI; `HAKO_CHATGPT_ORIGINATOR` overrides it if that is ever refused. tools travel as prose, like the Claude sign-in, and hako hangs up at `</tool>` itself because this API has no stop sequences. the hosted studio cannot reach chatgpt.com from a web page (CORS); there, `:login openai` takes an API key
- **`:login` is a menu now.** sign-ins come first: Claude, ChatGPT, GitHub Copilot, GitHub Models (one already signed in just switches to it). API keys sit one level down in `:login api`, each named for who bills you (OpenRouter's GPT is OpenRouter, not ChatGPT; OpenAI's API is separate from ChatGPT). `:login <name>` still goes straight there. the first-run picker, `:providers` and the studio all read the same rows. bare `:login` used to sign in again to whatever was active
- API keys are unchanged; `openai` in the menus now says "OpenAI API key" so it is not mistaken for the ChatGPT sign-in
- **`:remote on` from anywhere, through the hako relay** (invite beta). the first time, hako opens a page to link this computer to your account (a passkey, or a code sent to your email); after that any browser signed in to the account, at hako.mithraeum.studio, lists your code sessions by folder and machine and drives the one you open. each folder you share is its own session with its own key. end to end: Noise XXpsk3 with a key only your devices hold, so the relay (or we) only ever route ciphertext; it keeps no chats and no content. tools still ask, `:auto` and friends stay desktop-only. `~/.hako/remote` (0600) keeps this machine's key, `<project>/remote` the folder's. `HAKO_RELAY_URL` and `HAKO_STUDIO_URL` point it at your own relay
- **no code to type on your own phone.** with `:remote on` (or `--serve --token`) and `tailscale serve`, a device signed in to tailscale as you just opens `https://<this mac>.<tailnet>.ts.net`. tailscale serve vouches for who is asking (`Tailscale-User-Login`, which it sets and strips from what the client sent), and hako lets in only this machine's owner, only through loopback, only under this machine's tailnet name. anyone else, a LAN peer, or a made-up header still needs the token

### changed
- **a menu leaves no trace.** open `:model`, `:provider`, `:theme` or `:login` and close it: nothing in the chat, nothing in the session log (it used to echo the command and print "theme: unchanged" or the whole list). a pick shows in the bar instead of a chat line; over `--pipe` and `--serve` it arrives as a `state` event
- the menus work the same everywhere: bare `:model` and `:models` opened a picker in the terminal but only printed the model in the Rei pane
- the provider is named honestly in the bar, `:accounts`, `-p` json, `--pipe` init and `/api/state`: a ChatGPT sign-in or a Gemini key said `openai`
- **without an account, `:remote` is tailscale.** it prints the three steps: `hako --serve --token`, `tailscale serve --bg 8787` (private to your tailnet, real https), and the phone's address with this machine's tailnet name filled in. it used to suggest `tailscale funnel`, which puts the agent on the public internet, or cloudflared/ngrok, whose servers end the TLS and read everything; those are gone. without tailscale it falls back to `--lan`
- **a phone gets less than the desktop.** `--serve --token` is reachable from another device, so there: every tool asks (auto mode in the rc or state is ignored, an "always" answer counts once), `:auto`, `:mode auto`, `:trust`, `:mcp`, `:skill install` and `:remote` are refused, and opening, listing and making folders stay inside the folder it was started in (`/api/find` searches nothing). remote approvals go in the session log. `/api/state` says `"remote":1` and offers no places list or folder search, so the studio's folder browser starts in the project. pinned in `make test-serve` (fails on the old binary)
- **`:remote on` shares the session you are in.** the same listener `--serve` uses starts inside this terminal session (`:remote on [port]`, default 8787) and prints the `tailscale serve` line and the phone's address. a device sees every chat line, tool and turn end; what it types joins this terminal like typed input; an approval shows in the terminal and on the device and whichever answers first wins. while it is on the whole session is locked down: auto mode is ignored (the bar says ask), "always" is not offered, a device cannot widen permissions or open a menu on your desk, and the bar shows `remote N` (devices watching). `:remote off`, quitting, or two idle hours end it. one session log, nothing runs twice. POSIX only for now. harness §3t
- **the phone answers questions and menus too.** with `:remote on`, a model's `ask_user` question and any menu open at the desk show on the device as well, and whichever answers first wins (the terminal popup closes on its own). they used to wait at the desk only, so a phone-driven turn hung on the first question
- **replies stream to the phone as they are written.** `--serve` and `:remote on` send the text in small batches (a `delta` event, about every 120 ms) and then the finished message, which replaces it. pinned in `make test-serve` and harness §3t
- **remote stops itself when left alone.** two hours with no request from a device (a turn or a waiting approval keeps it alive) and `--serve --token` exits and says so. `HAKO_REMOTE_IDLE=<minutes>` changes it, 0 turns it off

### fixed
- stop from a device did nothing while a local model was still reading the prompt; it now stops the turn the way ^C does
- a device that reloaded mid-turn showed "thinking" with no stop button and let you type over the turn; it picks the turn back up
- the lines `:remote on` prints with a token or a link secret in them reached devices watching the session; they show in this terminal only
- the `:remote` token was written to the session log in plain text; the lines that carry it are shown, never logged
- `:login anthopic` said "no console URL"; a mistyped sign-in now suggests the one you meant
- **`--bench` in an untrusted project scored every model 8/43, silently.** tools were never offered, so only the tasks where the right answer is no tool could pass. the bench records tool calls and never runs them, so it counts the project as trusted for its run (nothing is written to disk)
- **typing during a turn could redraw the input line from freed memory.** the reader left a pointer to its own stack buffer behind; output printed before the next read redrew from it (ASan: stack-use-after-scope in `clRedrawLine`, under the harness's queued-message test). present in v0.2.4
- with `:remote on`, a local model's answer never reached the phone: the terminal had streamed it, so the copy for the device was skipped as a duplicate. same for a streamed openai-compatible answer
- a request to an openai-compatible provider with no endpoint set formatted a NULL url (gcc `-Wformat-truncation` found it)

## [v0.2.4] - 2026-10-15

the agent gets teeth: it can search, it can wait for a build, it can show you what it is about to do; and it speaks the skill format the rest of the ecosystem already uses. then three weeks of running it on a phone, a tablet and a desktop (inside itself, with Claude driving) found the bugs below. every one of them was silent.

### changed: the new look (2026-10-12)
- `mithraeum` is the suite's inks on a dark terminal (washi text, bright ultramarine, straw for tool lines, so red is left to errors); `washi` is new, for a light terminal. 19 themes, the same names in hake and hako studio
- in a 256-color terminal (terminal.app) each color maps to the nearest of the cube and the grey ramp; per-channel rounding sent warm paper to pink
- new icon, the suite's new look: two inks, ultramarine and vermilion, on washi, printed the way a risograph misprints: the block katakana コ (the character is drawn as a box). windows `.exe`, macOS `.icns` and the linux `.png` all regenerated from `assets/icons`
- the studio page embedded in `--serve` carries the same look (see hako-studio), and the home-screen manifest's colors follow it
- README banner and badges in the new inks

### fixed: housekeeping (2026-10-12)
- a small model that finished its task and then said nothing more got "Error: empty response from hako engine" under the work it had just done. silence after tools ran is the end of the turn now; silence with no tool use is still an error
- **an engine failure left the rei pane and the studio waiting forever.** a turn that errored out returned before its normal ending, so `--pipe` never sent `done`; every exit now closes the turn (harness: fails on the old binary)
- **after any approval the input bar vanished for the rest of the turn, and typing went unread.** the keyboard hand-over wakes the reader with SIGUSR1, the same signal that means "turn over"; the flag stayed set, so the reader left the turn as soon as it had the keyboard back. type-ahead and the bar now survive approvals (harness §3k2: fails on the old binary)
- **the second approval in a turn stranded part of the input bar above its prompt** and lost the `● run_shell  …` header. two causes: the header and diff were printed bare while the bar could be up, and the bar's own draw and erase took no lock, so the keyboard reader redrawing it as an approval handed the keyboard back raced the worker printing the tool's output (1 run in 4 under load). both fixed; pinned in the pty harness (§3k counts the rules at the second prompt)
- **the installer refused iSh.** `install.sh` (behind `mithraeums.github.io/hako.sh`) knew only x86_64 and arm64, so on iSh (32-bit x86) it stopped at "unsupported linux arch: i686". anything without a release binary now builds from source (`SOURCE=1` forces it), and a failed tag lookup falls back to a source build instead of exiting
- **the windows `.exe` still carried the old hakoCLAW icon.** `icon/hako.ico` and the leftover `icon/hako.iconset` predated the current mark; regenerated from the shared masters. `make icons` called a script that no longer existed; it runs the suite's icon builder now
- **dragging the window still left a staircase of top rules** (terminal.app, any session with a few commands or a full screen). a drag sends resizes faster than the bar can be drawn, so a bar drawn at one width landed after the window had moved to the next, and the next erase climbed short. the bar now waits until the width has held still for 150 ms (or the next key) and draws once; the spinner and other output wait with it. reproduced in terminal.app before and after; `make test-tty` pins "a burst of resizes redraws once" (the old binary drew 12 times)
- `:help` lists `:name`, `:color`, `:mouse`, `:mode`, `:e`, `:o` and `:remote`, which worked but were missing from it. `make quick` is gone; plain `make` is the same `-O0` build

### fixed: hardening pass before tag (2026-09-30)
found by a new mutation fuzzer (`make fuzz`, ASan+UBSan over every parser that reads model output or provider JSON) and by driving `--serve` with curl. every one of these is reachable from text nobody controls
- **security: another website could drive `hako --serve`.** the Origin check compared prefixes, so a page at `http://127.0.0.1.evil.example` or `http://localhost.<anything>` passed it and could post prompts and approvals to an agent that runs shell commands; and a DNS-rebinding page (same-origin to itself, no Origin on a GET) could read the chat and files. the host is now matched exactly (loopback, a private-network address written as numbers, or the bound address) on both Origin and Host. with `--token`, the token cookie (SameSite=Strict) is the proof instead, which also un-breaks the tunnel flow: a tunnelled page's POSTs were refused with 403 because its https origin is not local. pinned in `make test-serve`; 3,000 malformed requests against an ASan build: no reports, still serving
- **`hako --serve` wedged for good on any picker.** `:model`/`:provider`/`:sessions`/`:theme` and the model's own `ask_user` emit `choice_request`; the studio UI had no handler, and nothing (not even stop) could unpark the wait. the UI renders it now, and `/api/stop` releases any parked answer or input
- **a stale answer approved the next tool.** `/api/approve` accepted an answer when nothing was waiting and kept it; the next approval resolved itself with it. answers are only taken while a request is pending (`{"ok":false}` otherwise), and the wait is armed before the request is visible so an instant answer is never lost
- **heap overflow in the `<parameter>` tool dialect.** the normaliser sized its output at twice the input, but escaping can make a value six times longer. grown as it goes now
- **a bare `<invoke name="write_file">` lost its tool name** in that same normaliser, so the call could never run; and the dedicated `<invoke>` path built its arguments in a fixed 8 KB buffer that cut large writes short. both fixed
- **stack overflow in the markdown renderer** on a long bold/code span (`j += snprintf` past the buffer), and in the OpenAI-compatible stream on a long streamed tool name. a clamping `hkCatf()` replaces the pattern where the input is unbounded
- **the session state file could carry stack memory.** past 8 KB (a long plan plus skills) the writer handed the over-count to the write call; every key after the plan was also lost. clamped, and the plan is written last
- a long plan item over-read a stack buffer; the `:color` list sat 16 bytes from overflowing
- **Claude over OAuth did not stream, and lost text.** the anthropic path held the whole answer back, then printed it raw at column 0 (no rail, no wrapping, no markdown); and printed none of the prose before a text-dialect tool call. it streams live now and goes quiet at the first tool tag, like the local engine; `--pipe` gets that prose too. pinned against a local fake of the anthropic SSE API (`tools/tty/fakeanthropic.py`)
- **the input field placed the cursor by bytes.** after `é` or an emoji it sat cells to the right, which read as stray spaces after a paste; wrapping was miscounted the same way
- **ctrl+o while typing threw the line away.** kept now
- **`worked for Ns` printed at every spinner stop**; above the tool calls and the approval prompt. one line, after the turn
- **an "always" approval was silent forever after**, which made ask mode look broken. the first tool it lets through says so; every approval decision is a `system` row in the session log
- `:skill install` names what it installed and where
- `:help` in `--pipe`/`--serve` is one command per line, sized for a pane, without the CLI-only keys
- **the browser build did not compile** (33 errors, all code added since august without the wasm guard). hako studio builds `hako.c` from `main` every night, so pushing this release would have stopped the hosted studio updating. fixed, and **`make wasm-check`** guards it
- **remote and serve tokens came from `rand()` seeded with the time and pid**; guessable, and they are all that stands between a tunnelled agent and the network. they come from the OS entropy source now (`getentropy`, `/dev/urandom`, `rand_s`), with no weak fallback; the OAuth PKCE verifier too
- uploads claim their file name with an exclusive create (two at once could pick the same name); a small upload reports bytes, not "1 KB"
- `-p --output-format json` reported a dead local engine as "empty response"; it carries the engine's own words and exit status now
- **every approval in the rei pane and the studio waited five seconds** before it was even shown; the tool gate waited for a keyboard reader that `--pipe` and `--serve` do not have. 7.1 s → 0.45 s from prompt to approval box; `make test` 34 s → 7 s for the same reason. pinned in `pipe-conformance.py`
- **`theme=` in `~/.hakorc` was never read**; only the agent's own saved state was. it is read now (same precedence as the other keys), and a theme only the editor has (gruvbox, dracula, …) uses your terminal's own colors instead of being ignored
- release CI runs `make test` (linux, macOS, FreeBSD) and `make test-serve` (linux) before building; the **linux release is built `RELEASE=1 WEB=1` like the others** (it was `-O0` with no studio UI); every package carries LICENSE
- `hako -v` prints `hako v…` like `hake -v` and `hakm -v`; SPDX license line on every source file
- **the editor's 18 themes, in the agent too**; the same names as hake and hako studio, generated from hake.c (`hako-edit/tools/themes.py`; `make test` fails if the copy drifts). mithraeum and nord look as before; light themes keep body text in your terminal's own color, since the agent never paints a background. `claude` and `mono` are gone; `terminal` stays as the unlisted fallback. **the picker looks like the editor's**: title, divider, `▸`, `n/18` when it scrolls, all 18 at once on a tall enough terminal. the theme picker's name buffer held 16 entries while the count passed to it did not stop there
- **`run_shell`'s timeout did nothing on linux or iSh.** it relied on `set -m` to put the command in its own process group, and dash/busybox sh refuse job control without a tty, so the watchdog killed nothing: `sleep 30` with a 2 s limit took 30 s. the deadline is kept in C now (fork, own process group, poll, kill the group). found by running the tests in debian and alpine containers. the command's stdin is `/dev/null` (it can never read the keyboard hako owns) and its script is a `mkstemp` file, not a guessable `/tmp/hako-cmd-<pid>.sh`
- `make test` builds on musl (it assigned to `stdout`, which musl declares const)
- zero warnings on Ubuntu's gcc 13 at `-O2` with `_FORTIFY_SOURCE` (the release build): the history path falls back to the global one rather than clipping, two message buffers were a byte short, and every ignored `write()`/`system()` result is handled
- **`--pipe` init now says `"protocol":2`.** hake reads it and, finding none, greeted every session with "agent: … (protocol 1)"; its own name for the old wire without approval prompts. pinned in `pipe-conformance.py`. `--help` lists `--no-splash` and the `pump` spinner; `:expand` completes on Tab
- the README documents `~/.hakorc` (every key the agent reads, which ones it shares with hake) and `make test` checks each documented key really applies. the theme and local-model lines were out of date
- **startup's prompt build: ~97 ms → ~5 ms.** the ENVIRONMENT block spawned a shell per tool name (18 `command -v` calls; far slower under iSh's emulator) and printed each tool's absolute path into the prompt; tokens the model never needs, contradicting "never use absolute paths", and the user's home directory in every request. it walks `PATH` in C now and lists names only: ~120 fewer tokens on every cold local turn. `--bench` on hako-sho: unchanged (22/43 → 22/43)
- **local models search instead of listing: hako-sho 22/43 → 26/43 correct on `--bench`** (39 → 40 well-formed), no task worse. RULE 1 sent every "find" to `list_dir`; one sentence now says where `grep` and `glob` belong. two other prompt edits were benchmarked and rejected (trimming the repeated write_file guidance lost create-game; extra examples were noise)
- **first recorded `--bench` of hako-sho** (q4_k, CPU): 39/43 well-formed, 22/43 correct (`tools/bench/results/`). 7 tasks need tools the local surface leaves out by design (web_fetch, todo, remember, ask_user); the main miss is `list_dir` where `grep`/`glob` belongs
- `make test` used the real `HOME` and left a `~/.hako/projects` entry behind for every temp dir it trusted
- `make WEB=1` after a plain `make` said "nothing to be done" and shipped **no UI**; UI edits never re-embedded. the bundle and the build flags are prerequisites now

### fixed: text that vanished with no error
- **a backslash on a network chunk boundary deleted the whole chunk.** the JSON scanner found the closing quote with a lookbehind that cannot tell `\"` from `\\"`, so a value ending in a backslash returned nothing; and the stream loop skipped that delta entirely. `chat\n` split as `chat\` + `n…` arrived as `chatn`. scans walk forward honouring escapes now, in every place the idiom lived. this is a shared helper: it affected every string value ending in a backslash, not only streaming
- **a line longer than the read buffer was silently cut.** `fgets` returned it in pieces; the head parsed as truncated JSON and every continuation was dropped. lines are reassembled whole now, on both the anthropic and OpenAI-compatible stream paths
- **anthropic's overload was reported as "empty response".** it arrives as an SSE *error event* the delta loop never looked at. it is recognised, **retried once**, and named when it persists; `-p --output-format json` reports the real reason instead of a fixed string
- **a tool call with only a closing tag ended the turn.** everything downstream keyed off the opening `<tool_call>`, so `{…}</tool_call>` ran nothing, showed nothing, and never reached the repair nudge. repaired in place; any response carrying tool debris but no runnable call is asked for one clean call instead of ending
- **`read_file` truncated at 100 KB without saying so.** the model rewrote large files from the first 100 KB and destroyed the tail. truncation is announced with the real size and an explicit warning; `run_shell` says when its capture limit was hit
- **the paren tool dialect double-escaped**, turning the model's `\n` into a literal backslash-n in every file written through it

### fixed: the terminal
- **a freeze after a successful edit.** the keyboard handover between the worker and the input reader could be skipped in a narrow gap, leaving two readers on one fd: the approval either waited forever or reported a denial nobody made. the claim is unconditional now and the reader re-acknowledges while parked
- **pasting.** CRLF inside a bracketed paste became two spaces per line; a pasted tab hit the completion key and vanished. one space each now; UTF-8 was always fine
- **the chat duplicated on every keyboard toggle on iSh.** the resize handler reprinted the transcript; the terminal had already reflowed it. only the bar redraws now
- **`--debug` let the engine write straight to the terminal**, over the input bar. its stderr is always captured and printed through the normal path as `engine:` lines
- **`read_file` on a directory returned 0 bytes**, which the model read as "empty" and retried forever; and the repeat guard remembered only the last call, so alternating between two useless calls never tripped it. both fixed
- the legacy-state warning told iSh users (whose project *is* their home directory) to delete their global state. suppressed in that case

### fixed: after `:login`
- signing in kept the previous provider's model selected, so the next turn failed on a model the new provider had never heard of. the model heal that `:provider` already did now runs after every login path

### added: you can see what happened
- **system notices are logged.** errors, engine failures, repeat-guard stops and empty-response reasons were display-only; a failed session logged one line. they are `system` rows now, and the log usually says why on its own
- **`~/.hako/startup.log`** under `--debug`: each startup phase and its elapsed time, so a launch that dies on a phone leaves the phase it died in behind
- **ctrl+o is a transcript screen** (alternate buffer), not an in-place expansion; the in-place version could not be made correct against a terminal that scrolls
- the engine's own words on failure (`it said: …`, with the signal that killed it), and `killed by signal 9 — out of memory` when that is what happened

### changed
- **comments: 7.4% → 3.4% of the file.** long rationale blocks moved verbatim to `.claude/hako-code/RATIONALE.md`; the source keeps short headers
- stream buffers grow geometrically instead of one `realloc` per token
- zero warnings under **gcc** as well as clang (35 fixed, not suppressed; including eight unterminated `strncpy` copies and a URL that could be truncated before reaching the shell)

### companions
- **hako-edit v0.1.7** and **hako engine v0.0.4** ship with this release; the `--pipe` protocol and local token streaming span the pairs

### fixed: turns that showed you nothing at all
- a reply was hidden if it *looked* like a tool call, and executed only if a **different**, narrower set of markers matched. when the two disagreed (or when they agreed and the parser then extracted nothing) the text was suppressed, no tool ran, and the turn ended having displayed nothing. both decisions now use the same test, and if a reply is hidden as a tool call that turns out not to parse, it is shown anyway with a note. a silent turn is the worst outcome: nothing to read and nothing to debug
- **an untrusted project was told it had tools it did not have.** anthropic only receives the tools schema when the project is trusted, but the prose tool prompt went out regardless; so on a fresh checkout the model believed it could read and edit files, emitted tool syntax nothing would execute, and every such turn came back empty. it is now told plainly that it has no tools until `:trust`, and to say so in one line rather than pretend
- **streaming replies reported one output token.** an anthropic SSE stream carries usage twice: a placeholder in `message_start` and the real figure in `message_delta`. usage read the first match, so `:usage` and the status line reported `↓1` for a full reply and undercounted cost accordingly

### changed
- the splash tagline is "agent harness" rather than "standalone llm agent"; it runs other people's models and speaks the open Agent Skills format, which is the more accurate and more useful claim

### fixed: the splash no longer lives in your scrollback
- the startup logo was drawn into the normal screen buffer, so scrolling back through a session meant scrolling past a full screen of blinking logo to reach the actual transcript. it now draws in the alternate screen buffer and leaves it on the first keypress, so the terminal is restored exactly as it was and the scrollback holds only the session

### fixed: `make` no longer asks for your password on every build
- `SIGN` defaulted to "on whenever a `hako-dev` signing identity exists", so anyone who had ever set one up got a keychain prompt for every single build; including the overwhelming majority that never serve over the LAN. it is opt-in now: `make sign` or `make SIGN=1`. plain `make` compiles, attaches the icon and stops, which is what the comment above it already claimed it did
- signing is still what lets `--serve --lan` accept connections from a phone, so the `--serve` banner now says to run `make sign` if a phone cannot connect, rather than leaving you with a socket that dies on the first read and nothing logged
- bonus: an unsigned build keeps its icon. `codesign` refuses a binary carrying a resource fork, so signing had been silently stripping it

### added: `--bench`: is the model calling the right tool?
- `hako --bench tools-v1.jsonl` scores tool-call reliability and prints JSON. two tiers: **well-formed** (exactly one parseable tool call came out) and **correct** (the right tool, with the expected argument). deterministic, no network beyond the provider, works against any provider; cloud or local
- it runs the **real parser on a real turn**. only execution is neutralized: the tool call is recorded and a stub returned instead of touching the disk. a second parser written for the bench would drift from the one that ships, and the number would then be about the bench rather than about hako
- a task with no expected tool is a restraint test; the right answer is to call nothing. small models reaching for a tool on "hey there" is a real failure this project has hit before, and scoring it the other way would push in the wrong direction
- ships with a 12-task starter suite at `tools/bench/tools-v1.jsonl`. verified to discriminate: a stub that answers correctly scores 12/12, one that narrates instead of calling, picks the wrong tool, passes the wrong argument, fires two calls at once, or reaches for a tool on a greeting scores 0/12
- this is the measurement the model work was blocked on. run it against the stock model before spending anything on a fine-tune: if the number is already high, there is nothing to buy

### added: output that survives a phone
- **text wraps.** output relied on the terminal's own soft-wrap, so every line longer than the window continued at column 0 and lost its gutter. on a desk terminal that is untidy; at 34 columns on a phone it runs prose, tool output and prompts together at the left edge. wrapping now happens in hako, counts cells rather than bytes, never splits an ANSI escape, and indents continuations to the gutter
- **streaming renders like everything else.** the streaming path wrote deltas straight to stdout, so a streamed reply got no markdown, no wrapping and no gutter; it looked like a different program from the same answer unstreamed. deltas are now line-buffered and handed to the same renderer
- **wider markdown.** heading levels are distinguished (the level was computed and then discarded), task checkboxes render as `○`/`✓` sharing the todo tool's glyphs, ordered lists keep their numbers as markers, and `---` draws a rule. code fences wrap instead of running off the edge
- **CJK and fullwidth glyphs measure as two cells.** everything counted as one, so any box drawn around text containing them (including the 箱 in the banner) came out a column short
- **tables and links render.** a table row drops its outer pipes and reads as cells separated by a divider; the `|---|:--:|` separator row becomes a rule, since it is pure layout for a renderer that aligns columns and this one does not. `[text](url)` shows the text with the target after it. both are line-local, so they cost no block buffering; and a column-aligned table is unreadable at phone width anyway
- **a blank line is spacing again**, not a row of floating gutter markers
- **an unclosed code fence no longer poisons the session.** the fence flag was global and never reset, so one reply that opened ``` and never closed it left every later turn rendered as code

### added: the mithraeum rail
- the identity used to live in the splash and then disappear thirty seconds into a session. a turn now opens with the keystone and runs down a rail; tool calls hang off it as ledger entries and their results indent beneath. two columns wide, so it survives a phone; it needs color and box-drawing, so plain, piped and narrow terminals fall back to the previous gutters unchanged

### added: `ask_user`
- the model can put a real choice in front of the user instead of writing options as prose and hoping. options are plain text, one per line; the shape the todo tool already proves small models emit reliably. at a terminal it renders through the same picker as `:model` and `:theme`; over `--pipe` it follows the request/reply shape tool approval established; with no terminal it announces the question, defaults to the first option, and **says that it defaulted** rather than reporting a choice nobody made
- tool approval now uses that same picker at a terminal, so `[y] once / [n] no / [a] always` is arrow-selectable. non-interactive runs keep the typed prompt

### fixed: Anthropic context windows and prices were a generation out of date
- `hkContextWindow()` reported **200K for every anthropic model**. the current models are **1M** (Haiku 4.5 is the 200K exception), so compaction fired at around 140K on a model with a million tokens of room; throwing away conversation that did not need throwing away
- the price table had the Opus tier at $15/$75 and no rows at all for the 5-series, so those fell through to a generic rate and `:usage` misreported cost. opus tier is $5/$25; sonnet 5, Opus 4.6/4.7/4.8 and Fable 5 now have their own rows
- the default model id carried a date suffix; current ids are bare. the curated offline fallback list now leads with Opus 5 and Sonnet 5

### added: it remembers, and it keeps a plan
- **`remember`** saves one durable fact to one file: a decision and why, a convention, a trap and its fix. `<cwd>/.hako/memory/` for this project, `~/.hako/memory/` for everywhere, project first when both apply. `:memory` lists what it knows, `:memory forget <name>` drops one. files are plain markdown, so they can be edited or deleted by hand like any other note
- **`todo`** records a plan for a multi-step task as plain text; one step per line, `[ ]` or `[x]`. sent whole each time, so it replaces rather than accumulates. `:todo` shows it, `:todo clear` drops it. plain text rather than nested JSON because a 3B emits `[x] thing` reliably and a nested object only sometimes
- both live in the **system prompt, not the conversation**, so compaction cannot fold them away; the two things most worth keeping through a long session are exactly what a digest would flatten. both survive a restart

### added: Agent Skills, the open standard
- skills install straight from GitHub: `:skill install owner/repo` takes a whole repository of them, `:skill install owner/repo/skills/name` takes one. a plain URL still installs a single markdown file. no git, no tar, no zip; the contents API lists a directory and raw.githubusercontent serves the files, both over the curl path that was already here. `skills/` is tried first, since that is where a repo of skills usually keeps them, and the repository root second
- a folder without a `SKILL.md` is not a skill, and is now rejected *before* anything is written rather than after, which used to leave a half-installed directory behind
- **skills are read from four places**, nearest first: `./.hako/skills`, `./.claude/skills`, `~/.hako/skills`, `~/.claude/skills`. same name in two of them loads once, and the closest to the work wins. a project that already carries skills for another agent works without copying anything
- this is the [Agent Skills](https://agentskills.io) format; a folder, a `SKILL.md` with `name` and `description`, and progressive disclosure in three stages. hako already stored and loaded skills that way; what was missing was a way to get them

### added: project context from files you already have
- `AGENTS.md` and `CLAUDE.md` in the working directory are read as project context, after `.hako/HAKO.md`. first match wins, and the prompt header names the file it came from. hako no longer needs its own file in a repo that already explains itself to another agent

### added: a machine-readable result
- `--output-format json` with `-p` prints one JSON object on stdout and nothing else; `response`, `provider`, `model`, token usage, session id, version; and exits 0 on success, 1 on failure. live tokens, spinner and color are suppressed in that mode, because stdout belongs to whatever is parsing it
- `-p -` reads the prompt from stdin, so a caller does not have to fit a task into one shell-quoted argument
- together these are what another tool needs to drive hako as a subprocess

### added: search, at last
- **`grep`** searches file contents across the project. literal by default; `*` and `?` turn it into a wildcard match. optional `glob` narrows which files are read, `path` narrows the directory, `ignore_case` does what it says. capped at 200 hits, and binaries and 19 junk directories (`.git`, `node_modules`, `target`, …) are skipped by name before anything is opened
- **`glob`** finds files by name. `*` and `?` stay inside one path segment, `**` crosses directories, and a pattern with no `/` matches the file name alone; so `*.c` means what you expect
- **`web_fetch`** reads an http(s) URL as text, markup stripped, JSON left alone
- the matcher is hand-written rather than POSIX `<regex.h>`: mingw-w64 does not ship that header, and a grep that behaves differently on one of five platforms is worse than a simpler one that behaves the same everywhere. both tools walk through the same seam as every other file operation, so they work in the browser build; which matters more than it sounds, because wasm has no shell, and without them the agent in a tab could not find a file at all
- local models get `grep` and `glob` too. a 3B without search invents filenames

### added: `:use`, a skill as a mode
- `:use <skill>` puts a skill's full instructions into every request until `:use none`. `:use` on its own opens a picker. it persists with the session, so it survives a restart
- this is the half that was missing. a skill was a description the model could take or leave; now one of them can be a mode it must follow

### added: context that does not simply run out
- long sessions used to end by hitting the provider's ceiling, because every message was re-sent on every turn with nothing counting the cost. at 70% of the window the middle of the conversation now folds into a digest, keeping the opening request and the recent turns verbatim. measured on a tool-heavy history: 12,564 tokens to 3,250
- the digest is built from the messages, not by asking a model to summarise them. a summarisation call in the middle of a turn is another request that can fail, cost money, need auth and take seconds; on the code path that is already in trouble
- `:compact` forces it. `:usage` shows how full the context is. `context_window` in `~/.hakorc` corrects the guess for a custom endpoint

### added: diff preview before you approve
- `write_file`, `edit_file` and `edit_lines` show what they are about to change, with the unchanged head and tail folded away, before the `[y/n/a]` prompt. approving a file rewrite you cannot see is not consent. the preview also rides the `--pipe` protocol, so the editor pane and the browser can render it

### added: prompt caching (Anthropic)
- the system block is marked cacheable. if a host rejects it, caching is switched off and the turn is retried once rather than failing. `:usage` reports cache reads and writes

### changed: skills are summaries until you need them
- nine installed skills were about 23 KB of system prompt on every turn whether or not any of them applied. now the description goes into the prompt and the body arrives through the existing `read_skill` tool. measured with the mithraeum skill set: 7,418 tokens to 2,794. skills under 1600 bytes are still inlined whole, because the round trip would cost more than the text

### changed: the agent loop has room to work
- the tool-call cap goes from 8 iterations to 25. eight is two reads and a write
- with more room, a model that cannot make progress repeats the same call further. the same tool and arguments three times in a row now stops the turn with an explanation, instead of spending the remaining iterations on it

### fixed: `run_shell` had no timeout at all on macOS
- the 10-second cap was applied only `if command -v timeout` succeeded, and macOS does not ship `timeout`. a hung command wedged the turn forever with nothing to do about it
- the obvious repairs do not work either: `perl`'s `alarm` kills perl, and `timeout` kills its direct child, but an orphaned grandchild keeps the pipe open. measured: `sleep 30` capped at 2s still took 30 seconds to return. the command now runs in its own process group under `set -m` and the watchdog kills the group; 2.0 seconds, with whatever output it produced. plain POSIX shell: no coreutils, no perl, nothing to probe for
- default 120s, `timeout` accepted per call up to 600, `shell_timeout` in `~/.hakorc`. a coding agent that cannot run `make` is not a coding agent

### fixed: eleven of thirteen providers never streamed
- every OpenAI-compatible provider returned its answer in one lump after a long silence, which on a slow model is indistinguishable from a hang. the request simply never asked to stream. it does now, and the deltas are reassembled into exactly the shape a non-streaming reply has, so extraction and tool dispatch run on the same code as before rather than a second, subtly different path
- split `arguments` fragments and parallel tool calls both survive the trip. the tool-call index is read from inside `tool_calls`: the choice carries its own `index: 0`, and reading that one collapses every parallel call into the first slot

### fixed: tool approvals never reached the editor's Rei pane
- the agent emits `tool_request` with a `name`; the editor was listening for `permission_request` with a `tool`, and replying `permission_response`/`decision` where the agent reads `approve`/`answer`. nothing overlapped, so every write tool in the pane waited forever with no prompt shown. `PROTOCOL.md` and the browser UI both say `tool_request`, so the editor was the stale side. fixed in `hake.c`, which now also renders the diff and understands the new `net` permission kind. (Requires hako-edit built from this change.)
- a slash command sent over `--pipe` without its leading `:` was silently ignored. it is normalised now, and an unrecognised command answers instead of going quiet

### fixed: a model-supplied URL reached the shell unquoted
- `hk_http_curl_cmd` interpolated the request URL into a shell command without quoting. that was safe while every URL came from configuration; `web_fetch` takes one from the model. URLs are quoted, and validated for scheme and character set before that

### fixed: plain `make` stopped building the binary
- with a hako-studio checkout beside this one, the generated `hako_web.h` rule became the first target in the Makefile, so `make` regenerated the bundle and stopped without ever linking `hako`

### changed: housekeeping
- `make test` runs a unit suite (`tools/tests.c`) over the matcher, the directory walker, the path jail, URL validation, the HTML stripper, tool aliases, both wire schemas, the diff preview, the shell timeout, the SSE parser, compaction and the skill loader. it is meant to be run on every target, iSh included
- duplication pass: one JSON key scanner behind the string/int/object extractors, one `hkJsonFirst()` for the argument-spelling fallbacks that were open-coded 23 times, one `hkToolPath()` for the trust-and-resolve preamble, shared error strings, seven dead macros removed
- the `<=8000 LOC` budget in the project notes was aspirational and had been wrong for six releases. it is now `<=13000` against 12,695, recorded with the reasoning: `hako.c` has ~150 comment lines and no dead functions, so the sweep that cut 1,000 lines from the editor has no equivalent here

## [v0.2.3] — 2026-08-14

The agent grows a browser.


### Fixed — requests that never left the machine
- **Header buffer overflow.** Authorization headers were built into `char hdr[1024]`. An OAuth access token runs past a kilobyte, so `snprintf` truncated it mid-value and dropped the closing quote; the shell then died on an unterminated string and the turn reported "empty response". Buffer is 8192, and a command whose quotes do not balance is refused with a diagnosis instead of executed.
- **Doubled endpoint path.** Compat bases already ending in `/openai` or `/v1` had `/v1/chat/completions` appended, producing `/v1beta/openai/v1/chat/completions`. Only the missing part is added now.
- **Credentials were not trimmed.** A pasted key carrying a trailing newline split the curl command in two. Secrets are trimmed wherever they enter, and the assembled command is stripped of newlines.
- **Credentials were cross-filed.** `clCredsCaptureCurrent()` saved the live key under whatever label was current, so an OAuth token could be written as another provider's API key — after which every request sent the wrong secret to the wrong host, surfacing as "over limit" or "invalid key". Capture refuses when the live token belongs to a different provider.
- **Gemini 2.5 returned nothing.** It spends `max_tokens` on reasoning and answers `finish_reason: stop` with no content field. Requests to the Gemini compat endpoint with a 2.5 model send `reasoning_effort: none`.
- **`:trust` could not grant trust** where `fopen` does not exist. The marker is written through `hk_fs_write`, like the rest of the agent's state.

### Added — `--token`
- `--serve --token [VALUE]` requires a secret on every request; omit the value and one is generated. Accepted as `X-Hako-Token`, or once as `?t=…`, which is exchanged for an HttpOnly cookie and redirected away so it does not sit in history. Comparison is length-independent. This is what makes it safe to reach your own machine through a tunnel.

### Added — `--serve` on Windows
- The server was fenced out of the Windows build entirely. Winsock differs from BSD sockets in five names, so those are shimmed and one server serves every platform: `WSAStartup`, `closesocket`/`recv`/`send`, `WSAGetLastError`, `getaddrinfo` in place of `getifaddrs` for the LAN URL, and `strcasestr` which the CRT does not ship. `make win-check` cross-compiles with mingw-w64 so this is caught at the desk rather than on a tag.

### Added — PKCE without openssl
- `clSha256Base64Url()` piped through the `openssl` binary, which does not exist in a browser and is not guaranteed on Windows. SHA-256 is now ~60 lines of C, verified against the standard vectors.

### Changed — the browser build tells the truth about itself
- `run_shell` is not offered where no process can be spawned, and `:providers` lists only what a page can reach — local models and OAuth flows whose token endpoints refuse cross-origin requests are hidden.
- The tool-approval gate is skipped: a wasm turn cannot yield to ask, so the question was being auto-denied while the front end reported "allowed". The browser is already the boundary — no shell, and only files the user handed over.
- Project trust is implicit for the same reason.
- `chdir`/`getcwd` exist in the wasm build, so a project is a real directory there and sessions belong to folders rather than all collapsing into one.

### Changed — macOS signing
- `make` signs by default once a `hako-dev` identity exists, because an unsigned binary has its inbound LAN connections dropped silently and every rebuild otherwise broke the phone. Extended attributes are cleared before signing, which iCloud-stored checkouts need.


### Added — `hako --serve`: hako studio, in-process
- New mode of the same binary: an HTTP + Server-Sent Events front end for the agent, at `http://127.0.0.1:8787` by default. `--port`, `--bind`, `--dir` and `--web DIR` alongside it. **`--serve` implies `--pipe`** — it is the identical JSONL command surface the editor's Rei pane speaks, carried over a socket instead of stdin, so there is one protocol to keep honest and one place a bug can live.
- **No child process.** HTTP threads enqueue commands, the serve loop runs them through the same `clPipeHandleLine` as `--pipe`, and every emit lands in a 2048-entry replay ring the browser reads as SSE. Nothing to respawn, nothing to wedge on a stale fd, and no `fork`/`exec` — which is what makes this mode viable where spawning is forbidden (iOS) and, later, in wasm.
- **Tool approval round-trips to the browser.** `tool_request` goes out on the stream, `POST /api/approve` hands `y`/`n`/`a` back to the blocked worker through a condition variable; `a` routes through `hkAllowAdd`, so "always" is scoped exactly as it is at a tty (project for read/write, exact command for shell).
- **The UI is embedded in the binary** (`hako_web.h`, generated from hako-studio's `index.html`), so one executable is the entire product and works with no network. `--web DIR` overrides it for UI work without a rebuild.
- Routes: `/api/state` (capability handshake), `/api/events`, `/api/prompt`, `/api/slash`, `/api/approve`, `/api/stop`, `/api/sessions`, `/api/history`, `/api/dirs`, `/api/models`, `/api/link`, `/api/open`, `/api/reset`, `/api/session/{rename,delete}`. Sidebar routes are thin wrappers over the functions the CLI already uses — `clEnumerateSessions`, `hkProjectStateDir`, `hkGatherModels`, `hkMithraeumRelocate` — so the browser cannot drift from the terminal.
- **Project switching in-process:** `{"type":"open","dir":…}` chdirs, reloads per-project state and credentials, replays the transcript, and re-announces `init` — on the command loop, so it can never race a turn in flight.
- Loopback by default. Cross-origin POSTs are refused, session ids are validated against traversal, and a non-loopback `--bind` prints what it is exposing.

### Added — `--serve` capability handshake
- `GET /api/state` returns the core's version and the list of features it implements. A UI that updates over the air will routinely be newer than the binary it is talking to; it asks rather than assumes.

### Changed — one emit sink for front-end output
- `clPipeEmitRaw` is now the single exit for every `--pipe`/`--serve` message; `clPipeEmitMsg`, `clPipeEmitDisplay`, the new `clPipeEmitDone`/`clPipeEmitInit` and the worker's turn-boundary emit all go through it. `init` gained `dir` and `version` (additive — unknown fields are ignored by existing front ends).

### Added — files, both directions (`--serve`)
- `GET /api/dirs` returns `files[]` alongside `dirs[]`, so the browser can offer a file picker and not just a folder picker. Tapping a file puts its name in the composer.
- `POST /api/upload?name=…` takes the raw request body as the file — `fetch(url,{body:file})` sends bytes with a `Content-Length` and no multipart wrapper, so there is no format to parse. Streams to disk (a phone video does not belong in a request buffer), lands in the **open project only** under a sanitized basename, **never overwrites** (`photo.jpg` → `photo-1.jpg`), caps at 128 MB, deletes a truncated file rather than leaving half of one, and announces itself in the transcript so the agent knows it arrived. On iOS the file input is the native Files/Photos sheet, which is the only route into a phone's storage from a browser.

### Added — home-screen identity (`--serve`)
- `/icon-180.png` (+ `/apple-touch-icon.png`, `/favicon`) and `/manifest.webmanifest` served from the embedded bundle. iOS ignores a `data:` URI for `apple-touch-icon`, so the icon has to be a real resource — it rides in the binary next to the HTML.

### Fixed — `:login` wedged `--serve`
- Commands that prompt on stdin (`:login`, `:logout`, `:auth`) parked the whole command loop on a terminal nobody could reach, with the browser showing nothing forever. Over `--serve` they now answer "that command needs the terminal" and return. `--pipe` is unaffected: the editor answers on the same channel.

### Fixed — a dropped connection could kill the listener
- `accept()` returning `ECONNABORTED` (or a momentary fd shortage) broke the accept loop, so **one** aborted connection left the server permanently deaf — including on loopback. Only a broken listening socket ends the loop now; transient errors retry, `EMFILE`/`ENFILE` back off.

### Added — `--serve --debug` request log
- Each request line, plus read/accept errno on failure. This is what identified a macOS firewall tearing down LAN sockets (`errno=57`, ENOTCONN) rather than any fault in the server.

### Changed — macOS builds are signed
- `make` signs the binary, preferring a self-signed `hako-dev` identity from the login keychain and falling back to ad-hoc. **This is functional, not cosmetic:** macOS silently blocks inbound non-loopback connections to an unsigned binary — handshake completes, socket dead by the first read — so `--serve --lan` hangs a phone with no error anywhere. With a certificate the firewall's designated requirement is `identifier + certificate leaf`, stable across rebuilds; with ad-hoc signing it is a bare code hash and every rebuild invalidates the allow entry. Signing and the Rez icon are mutually exclusive (resource fork), so the signed build carries no icon; `make SIGN=0` restores the old behaviour. Setup is in hako-studio's README.

### Fixed — every OpenAI-compat provider was called "openai" where it counted
- gemini, groq, deepseek, cerebras, xai, github-models and copilot all share `AI_PROVIDER_OPENAI`, and anything that asked the **enum** for a name got `"openai"` back. Consequences seen in one session: `:login gemini` filed the key under `openai`; `:provider gemini` auto-picked `gpt-4o-mini` (→ `404 models/gpt-4o-mini is not found`); and the fits-this-provider check agreed the two were compatible. Credentials, default-model selection and the fit heuristic now key on the **endpoint-derived label**, and one `HK_FAMILY` table holds each family's default model and name prefix — adding a provider is a row, not four scattered branches. (Same dead-data class as the curated-model-rows fix in v0.2.2, still live in three other places.)

### Fixed — a near-miss tool dialect cost the whole turn
- Models routinely emit `<tool_name="write_file">` for `<tool name="write_file">`, close it with `</invoke>` or `</tool_name>`, pass arguments as `<parameter name="path">x</parameter>` instead of a JSON body, and then **fabricate an `<observation>`** with invented results. `hkNormalizeToolDialect` repairs all of it at the single choke point inside `hkReactToolExecAll`, so the local-model, streaming and buffered paths all benefit. Fabricated observations are dropped: observations are ours to produce, and a model that writes its own has convinced itself it read a file it never opened.

### Fixed — turns could end silently
- If a response was suppressed as a tool call and then failed to parse, nothing reached the front end at all: the text was stored to the session jsonl and the user watched a spinner stop. A turn that says nothing now falls back to emitting the raw (normalized) text.

### Fixed — streamed prose never reached `--pipe`/`--serve`
- The streaming path wrote tokens straight to `stdout`. With Anthropic OAuth (which forces streaming on) the browser got tool chips and a `done` but never the model's answer, while the terminal had it. Also affected hake's Rei pane.

### Added — recover a stale OAuth token without a re-login
- An empty body from an OAuth provider triggers one silent `clOAuthRefresh` + retry per turn.

### Note
- `--serve` is POSIX-only for now; on Windows it prints that and exits. The rest of the binary is unchanged there.

## [v0.2.2] — 2026-07-30

Model lists stop being a hand-maintained table.

### Added — live provider model catalogs (cached)
- `:models` and the bare `:model` picker now read the **provider's own listing endpoint** instead of a compiled-in table: Anthropic `/v1/models`, any openai-compat host `/v1/models` (OpenAI, OpenRouter, Groq, DeepSeek, Mistral, Together, Fireworks, Cerebras, xAI), Gemini `/v1beta/models`, Copilot / GitHub Models `/models`, and ollama's `/api/tags` (which was previously the *only* live one). Auth headers are the same ones the chat POST already proved out.
- Cached per provider **and endpoint** in `~/.hako/cache/models-<provider>-<hash>.list`, refetched when older than **24h**. `:models refresh` (or `-r`) forces it. Fallback chain is **fresh cache → stale cache → curated `HK_MODEL_SUGG` table**, so an offline box, a missing key, or a provider with no listing route still gets a populated picker.
- Non-chat entries (embeddings, whisper/tts, image, rerank, moderation, guard) are filtered out, duplicates dropped, and the list is sorted **newest-first** where the provider reports `created`.

### Added — `/` filter + scrolling in the popup picker
- `clPopupSelect` now scrolls a **12-row window** and takes `/` to filter (backspace edits, enter commits, esc clears then cancels); the title shows `model (30/353)` as it narrows. Needed once a picker can hold OpenRouter's ~350 models — and `:theme` / `:provider` inherit it for free. Over-long ids are ellipsized instead of pushing the border. Piped/no-tty output caps at 40 numbered rows.

### Fixed — model auto-pick on provider switch
- The "prior model not valid" reset only ran when the provider **enum** changed, so groq → openrouter (both `AI_PROVIDER_OPENAI`) kept a foreign model id; and the enum check can't see gateway naming anyway — `gpt-4o-mini` "fits" openai but OpenRouter only answers to `vendor/model`. The check now runs on **every** `:provider` and, when the host publishes a catalog, uses **membership in that catalog** as the test. It keeps the compiled-in default when the host offers it, else takes the newest thing it does.

### Fixed — openai-compat hosts were all called "openai"
- `hkProviderLabel()` names a provider from its endpoint, so headers and messages say `openrouter` / `groq` / `deepseek` instead of `openai`. This also un-breaks the curated table: the `openrouter`, `groq`, `deepseek`, `mistral`, `together`, `fireworks`, `cerebras` and `xai` rows in `HK_MODEL_SUGG` were **unreachable** before, since the lookup only ever asked for the enum's name.

### Fixed — dead local model id persisted and was advertised
- A `mithraeum` model whose weights aren't installed (e.g. `hako-sho-stock`, from the naming scheme dropped in 2026-06) survived in `~/.hako/state` *and* `~/.hakorc`, printed in the banner, and silently fell back on every turn. Startup now relinks a merely-misplaced weight, else switches to an installed model and rewrites state, saying so once.

### Added — `--debug` visibility on the listing fetch
- `[models]` lines report the URL, byte count, and response head — or "no listing route" when a provider has no key/endpoint for it.

### Added — bare `:models` / `:providers` open the pickers too
- The singular/plural split was a memory tax: `:model` opened a picker, `:models` printed a list, and nothing said which was which. Bare **`:models`** and **`:providers`** now open the same pickers as their singular forms at a tty; **cancelling falls through to the text catalog** they always printed, and `:models list` / `:models refresh` force the text path.

### Added — shell-style TAB completion
- TAB used to fire only when **exactly one** candidate matched, so in the common case it did nothing. It now behaves like a shell: extend to the **longest common prefix**, and when that adds nothing, **list the candidates in columns** and redraw the prompt.
- Context-aware: colon commands; provider names after `:provider`/`:providers`/`:login`/`:logout`; theme names after `:theme`; model ids after `:model`/`:models`/`:pull` (from the live catalog); `on`/`off` after `:tools`/`:toolgate`/`:auto`; `native`/`prose` after `:toolmode`; plus `:skill`, `:skills`, `:mcp`, `:history`, `:trust`, `:sessions` vocabularies.
- **Path completion anywhere in a line** — `read src/ma<TAB>` completes against the filesystem mid-sentence, `~` expands, directories come back with a trailing `/` so a second TAB descends. Ghost-text acceptance on TAB is unchanged and still takes precedence.

### Added — press-any-key splash (`show_splash`, `--no-splash`)
- Full-screen splash before the REPL, matching hako-edit: the **HAKO wordmark** (the same block-letter art `hake`'s splash uses, byte-identical), the braille crate below it, `CODE`, version, tagline, and a **blinking "Press any key to start"** (SGR 5, same as the editor).
- **Sizes itself to the terminal** so a phone-sized window doesn't get a wall of art it can't fit: wordmark + crate at ≥26 rows; wordmark alone at ≥15 rows / ≥36 cols (block glyphs are the safe choice on terminals that mis-measure braille); crate alone when too narrow for the wordmark; and a single `箱 HAKO CODE v0.2.2` line below that. iPad-sized windows land in the wordmark tier or better.
- The banner that follows now prints the **wordmark above its box** rather than art inside it.
- This also **fixes the skewed banner border**: the art is braille (U+28xx), which terminals disagree about the width of — iSh on iPad renders it double-width, so the box's right edge got pushed off. The splash draws the art **borderless**, where a width guess can only shift centering, never break a frame.
- Interactive tty only; skipped under `--pipe`, `--no-color`, and non-tty. Off via `show_splash=0` in `~/.hakorc` (same key hako-edit uses) or `--no-splash`. Raw-mode failure never hangs the wait — it just proceeds.

### Added — `:help` opens in the popup box
- `:help` now renders in the same box the pickers use (as hako-edit does), so it scrolls, `/` filters it, and `esc` closes. Piped/non-tty still prints the flat list.

### Fixed — picker border skew on rows with a preview
- `:theme`'s swatch rows were one cell wider than the border: the row padded to `inner-1` and the trailing loop then added one more. Rows also measured their text with `strlen`, so any line containing a multibyte character (`·`) padded short and walked the right border left. Both now measure in **cells** (`clCellWidth` / new `clClipToCells`), and ellipsis truncation is cell-aware so a glyph is never cut in half.

### Fixed — picker on a phone-sized terminal (iSh, portrait)
- The footer hint (`↑/↓ move · / filter · enter select · esc cancel`, 45 cells) **wrapped** on a ~32-column screen. A wrapped hint is two rows while the in-place redraw assumes one, so every keypress repainted a row low and **stacked a fresh title bar** — the box appeared to respawn and smear as you scrolled. The hint now has a short form and is clipped by cells (never mid-glyph), so it always occupies exactly one row.
- Box width is clamped to the window and its height to `rows - 5`, and the box's lines are **reserved up front** so any scrolling happens once, before the redraw loop starts doing relative cursor math.
- **A lone `esc` now cancels immediately.** The follow-up byte read (which distinguishes `esc` from an arrow sequence `\x1b[A`) was blocking, so pressing esc did nothing until some other key was pressed. It now times out after 40ms.

### Added — `--debug` says why a picker fell back to text
- `[popup] text fallback: stdin_tty=… stdout_tty=… raw=…` — the numbered fallback has three possible causes and they're indistinguishable otherwise (emulated terminals like iSh can fail `tcsetattr`).

## [v0.2.1] — 2026-06-30

Incremental polish on top of v0.2.0. No behavior change for existing configs unless noted.

### Added — bare `:model` arrow-key picker
- Bare **`:model`** now opens the reusable `clPopupSelect` popup (the same one `:theme` and `:provider` already use) instead of only printing the current model. For the **mithraeum** provider it lists the installed `~/.hako/models/*/<id>.mlf2` weights; for a cloud provider it lists that provider's curated models. `:model <id>` still sets directly; non-tty (piped) still prints the current model.
- Reuse, not duplication: the curated per-provider model table was hoisted to a single file-scope source (`HK_MODEL_SUGG` + `hkCuratedModels`) now shared by both `:models` (list) and the `:model` picker (`hkGatherModels`). Ollama's live `/api/tags` path stays in `:models` (no network duplicated into the picker).

### Fixed — `~/.hakorc` no longer clobbered by a stale global state
- A provider/model/endpoint/api-key/etc. explicitly set in **`~/.hakorc`** was being overwritten by a leftover default in the **global** `~/.hako/state` (loaded after the rc), so a fresh project dir could silently come up on a stale provider. The rc now **pins** the keys it sets; the global state skips a pinned key. An explicit **per-project** state (`~/.hako/projects/<cwd>/state`) still overrides the rc — that's a deliberate choice, not staleness.

### Added — more tool-name + param aliases (models trained on other agents)
- Tool names: `write_to_file`, `save_file`, `insert_edit_into_file`, `read_text_file`, `execute_command` now alias to the native tools (join the existing `bash`/`str_replace`/… table).
- `write_file` params: also accept `contents` / `code` for the body and `filepath` / `file` for the path. Purely additive — distinctive names, no collisions.

### Fixed — output token cap truncated whole-file writes (all models, not just small ones)
- The default output cap was **2048 tokens**. A whole-file `write_file` emits the model's preamble prose *then* the entire file, so on anything ~150+ lines the file **truncated mid-`<write_file>`** — nothing landed, the model re-read the file, saw the old content, hallucinated "it reverted", and looped rewriting → escalating corruption. Observed live: a fully-capable Claude Haiku burned **15 turns** on a ~170-line pong that it could have one-shot.
- **Fix:** raise the ceiling on tool turns — Anthropic **8192**, other cloud / ollama **4096**, local `hakm` **3072** (default chat cap 2048 → 4096). A **stop sequence** (`</write_file>` / `</tool_call>`) ends the turn, so a high ceiling is *never spent* on a completed write — it only prevents truncation (the model's own higher `ai_max_tokens` is always kept). The local cap is kept lower than cloud's on purpose: a CPU-only 3B runs ~8 tok/s and its generation isn't streamed, so an over-large ceiling just freezes the spinner and pegs the fan; 3072 keeps a normal file whole without the grind (a local 3B rarely writes cloud-sized files).

### Added — function-call-paren tool dialect + read_skill disambiguation
- Small models sometimes emit a tool call as `name(k="v", k2="v2")` **inside** the tags — e.g. `<tool>read_skill(skill="tetris", path="tetris.py")</tool>` — instead of JSON. This parsed in **zero** passes, so it printed as prose and the model looped re-emitting it. New converter (`hkParenArgsToJson`) turns the paren form into `{"k":"v",...}` and runs it; wired into both the bare-`<tool>` and `<tool_call>` passes (values may be `"`/`'` quoted or bare; commas inside quotes handled; a body with no `key=value` falls through so prose can't false-trigger). Refactored the shared dedup+announce+exec+observation boilerplate into one `hkRunOneTool` helper.
- **`read_skill` over-triggering:** a 3B asked to "create a tetris game" reached for `read_skill("tetris", …)` (pattern-matching *game* → *skill*). Its tool description + the local prompt now state plainly that `read_skill` only reads files inside an already-installed skill and **cannot create anything — use `write_file` for new files/programs.**

### Added — `:sessions clear` + sharper autocomplete
- **`:sessions clear`** wipes this project's session logs (`history.jsonl` + `sessions/<sid>.jsonl`) and drops you into a fresh session; **`:sessions clear all`** does it for every project. Credentials, provider/model state, and trust are never touched — only chat logs. (`hkClearSessions`.)
- **Autocomplete** — the ghost-text prediction and TAB completion now read **one shared, complete command list** (`HK_COLON_CMDS`), so previously-missing commands (`:auto`, `:mcp`, `:exit`, `:q`) predict/complete too. The ghost now waits until you've typed **two** characters past the `:` (e.g. `:he`, not `:h`) so the suggestion is right more often and flickers less.

### Added — auto-orient + smaller local tool surface (make a 3B useful, structurally)
- **Auto-orient.** When a local model answers an actionable project request with **no tool call** — it asks *you* to do it, or refuses ("I can't see files on your system") — the harness now runs **`list_dir(".")` itself** and feeds the result back as an observation, so the model starts the next step from ground truth instead of a wrong premise. Once per turn, first-move only, trust required (the listing still passes the `[y]/[n]/[a]` gate). An intent gate (`hkLooksActionable`) fires on project work and *not* on greetings/concept questions — `"hey there"` can't false-trigger. The philosophy: don't beg a 3B to decide, hand it the observation.
- **Smaller local tool surface.** Dropped `edit_lines` and `read_skill` from the **local** (Qwen) prompt — a 3B misused `edit_lines` (line ranges past EOF) and hallucinated `read_skill` to "create" files. Fewer choices, fewer derails; both tools still exist and run for capable/cloud models. Local set is now `read_file` · `list_dir` · `write_file` · `edit_file` · `run_shell`.
- **Anti-refusal / "here" hardening (RULE 1 + 4).** "Work on / fix / improve / style / showcase **the website/site/project/app**" is now an explicit action → `list_dir(".")` first; "here / this folder / our website" always means the current directory (never ask its name or ask the user to list it); "I can't see or interact with files on your system" joined the banned-phrase list, and "when the user says you *can* see it, that's your cue to call the tool NOW."

### Changed — small-model harness (get tiny models across the finish line)
- **Renewable repair-nudge budget.** The one-repair-per-turn nudge now **renews after any successful tool call**, so a small model on a multi-step task (read → edit → run → confirm) that needed a nudge early can still get one at a *later* stall. It still can't loop: with no tool run between nudges, `repaired` stays set and the turn breaks after a single nudge.
- **More tool round-trips per turn** — `max_iters` 6 → **8** (override `HAKO_MAX_ITERS`), since each step on a local model costs an observation round-trip.
- **Concrete worked example in the local (Qwen) prompt** — a short two-step demonstration (`<tool_call>` read → observation → `<write_file>`) added to `QWEN_TOOL_PROMPT`. Small models copy patterns more reliably than they follow prose rules; the example is fenced as format-only ("never reuse these values") and lives in the system prompt (on-distribution for the Qwen SFT, separate from conversation history so it can't poison replies).

### Chore — discoverability
- `:help` now advertises that bare `:provider` / `:model` / `:theme` open the arrow-key picker, and lists `:theme` (previously omitted).

## [v0.2.0] — 2026-06-07 → 2026-06-20

### Added — `edit_file` + `edit_lines` (change part of a file, don't rewrite it)
- **`edit_file(path, old, new)`** — str_replace matched in **line space**, trailing-whitespace / CRLF tolerant, and **unique-required**. Not found → "copy it exactly, or use edit_lines"; matches >1 place → "add more surrounding lines to make it unique".
- **Indentation-tolerant match + reindent.** Small models routinely quote `old` without its leading indentation (`return a - b` vs the file's `\treturn a - b`). When the strict pass finds nothing, a relaxed pass matches ignoring leading whitespace; on a unique hit the replacement is **re-indented to the file's own indentation** (`hkReindentLike`) so significant whitespace (Python, Makefiles, tabs) survives. Verified e2e: sho (3B) now lands `edit_file` on the first try.
- **`edit_lines(path, start, end, new)`** — replace an inclusive **1-indexed** line range; `end` optional (single line); quoted-number params tolerated. Pairs with traceback line numbers.
- Both: trust + `[y]/[n]/[a]` approval gated (`ALLOW_WRITE`), honest `wrote N bytes (M lines)` chip, `✐` glyph, set the last-write target (so fence-autowrite still works), and **preserve the file's final newline** (a splice off-by-one that dropped the trailing `\n` when editing the last line was caught by a unit test + fixed).
- Wired into **every** tool-list surface (native schema, Qwen prompt, ReAct list, one-shot prose) with "prefer edit_file/edit_lines over rewriting" steering. Aliases: `str_replace`/`text_editor`/`edit` → `edit_file`, `replace_lines` → `edit_lines` (removed the old `edit_file` → `write_file` alias that would have shadowed the real tool).
- **Why:** small models burned the whole context re-dumping an 80-line file to change one line → truncation + overflow + corruption. Targeted edits are cheaper and safer.

### Added — local-model tool reliability (harness, not model size)
- **Greedy tool turns** — tool-call generations sample at temp 0 so the same prompt yields the same (parseable) call every run; ends "works once, errors next."
- **Cross-turn dedup** — one `(name,args)` seen-set threaded through the whole turn (was per-response only). A repeated call isn't re-run; the model gets a "(repeat) you already ran this" observation and the loop bails after one warning. Kills the read→write→read→write ping-pong that filled the KV cache and crashed the engine respawn on small-RAM boxes.
- **Stop sequences** — the engine ends the turn on a trailing `</tool_call>` / `</write_file>`, so there's no epilogue to mis-parse.
- **Raw `<write_file>` channel** — `<write_file path="…">…raw body…</write_file>` lets a tiny model write a whole file **without** JSON-escaping it (the single biggest small-model write failure); the agent C-escapes and routes through the normal trust-gated `write_file`. Liberal path parsing (`path=`/`file=`/`filename=`/`name=`/filename-as-first-line).
- **Bare `<tool>` dialect** — a 5th parser pass handles sho's `<tool>NAME</tool>\n{json}` form (name as tag text, args outside the tags) that matched none of the prior passes → previously 0 files written.
- **Truncated-call detection** — a `<write_file>`/`<tool_call>` opened with no closing tag = generation hit the ceiling mid-call (the silent "said it wrote, didn't"); now nudged specifically to re-emit ONLY the write, complete.
- **Write nudges** — a reply that shows a ``` code fence (or bare-claims "the file is updated") but calls no tool is nudged once per turn; intent now fires on **error/fix** signals too (a pasted traceback has no create-verb). When a target file is known, the harness **lifts a file-shaped fence and writes it itself** (approval still prompts) instead of nagging the model — guarded so it can't fire after a successful write or pick a one-line run-command fence over the real file.
- **History budget** — the redundant ``` fence is stripped from the *stored* assistant message when the same response also wrote the file (display unchanged), halving the file's token cost in context.
- **Over-run / re-dump guard.** After a successful `edit_file`/`edit_lines`, a small model often keeps going and re-dumps the *whole* file via `write_file` (reflowing tabs→spaces, clobbering the edit, looping to the iteration cap). A turn-scoped set (`hkWasEditedThisTurn`) plus a whitespace-insensitive content compare (`hkContentLooseEqFile`) detects the redundant rewrite, **skips the write so the edit survives**, and returns a "fix applied — confirm and stop" observation. Live: edit lands, re-dump skipped, tab preserved, the model says "fixed" and stops.
- **Brevity directive (RULE 3).** The local system prompt now tells the model to skip preamble ("Sure, I'll…") and step narration, confirm in one short line after a tool, and not re-paste file contents — trims the 3B's natural chattiness without touching tool behavior.
- **Tool-call SHAPE demo (not a narrated example).** The local Qwen prompt shows the `<tool_call>` / `<write_file>` *structure* with placeholders (`RELATIVE/PATH.ext`, `…the complete file content…`) and no `user:`/`assistant:` narration. An earlier draft used a fully-narrated example (`create run.sh` → `assistant: Created run.sh.`); a 3B **parroted the prose**, printing "Created run.sh." and claiming a file it never wrote. Dropping the narration + an explicit "never say you created a file unless you emitted its tool call and saw its observation" line fixes the false-write hallucination.

### Added — bigger local context
- **`HAKO_CTX` env**, default raised **4096 → 8192**. Qwen2.5-3B is GQA (`n_kv_heads=2`, `kv_dim=256`) so the KV cache is small (~300MB f32 @ 4096); **16384** fits the 8GB box and ends the recurring "context full — dropped oldest" spirals (which were also the source of the fan/heat — re-prefill thrash, not the model).

### Added — MCP client (stdio JSON-RPC)
- `~/.hako/mcp.json` servers, `mcp__server__tool` dispatch, exposed to the agent tool loop. Local models now **see** MCP tools (spliced into the Qwen prompt) and **fuzzy-resolve** mangled names (`mcp__x__y` → `mcp_-x__y`). `tools/call` verified live.

### Fixed — local model derailing into "as an AI language model" / "paste the file"
- A small model asked "why isn't pong.py working?" got a plain "please provide the contents" (RULE 1 read the question form as a concept question), then a 3B's in-context momentum kept it refusing — escalating to "as an AI language model I can't search files" even with tools available + trust on.
- **RULE 1 broadened:** any mention of a file by name, or asking to debug/check/look at/find/search something, is now an ACTION → read/list it first instead of asking the user. The plain-text carve-out is narrowed to GENERAL concept questions with no project file involved. New examples (`why isn't pong.py working?` → `read_file`; `it's in this directory` / `use ls` → `list_dir`).
- **New RULE 4:** the model is a real agent with working tools — NEVER ask the user to paste/provide a file's contents (it has `read_file`), NEVER claim "as an AI language model" / "I can't access files", and if the user pushes back, stop apologizing and call the tool. Verified live on sho (3B): the exact failing prompt now fires `read_file` and diagnoses the file.

### Fixed — truecolor palette muddy in non-truecolor terminals (e.g. macOS Terminal.app)
- The agent emitted 24-bit `38;2;r;g;b` unconditionally; terminals without truecolor (Terminal.app is the common one) quantize that to a muddy/greenish 256 approximation, so the brand palette didn't match the editor (a GUI that renders exact RGB).
- Now **detects truecolor** (`COLORTERM`/`TERM`, `HAKO_TRUECOLOR=1|0` override) and, when absent, **maps the palette to `38;5;N` itself** (`clRgbTo256` 6×6×6 cube + grayscale ramp) — a controlled mapping (gold→137, phosphor→101, bronze→173) beats the terminal's guess. Truecolor terminals are unchanged; the 16-color error chip passes through.

### Added — arrow-key popup picker
- A reusable in-REPL menu (`clPopupSelect`): themed box, `↑`/`↓` (or `k`/`j`) to move, enter to select, esc/`q`/`^C` to cancel, redraws in place and erases itself on exit. Optional per-row preview callback (nullable, ANSI-aware width).
- **Bare `:theme`** opens it with **live color swatches** per row (each theme's accent/success/tool blocks in its own palette); **bare `:provider`** opens it over the provider list and reuses the existing swap path. `:theme <name>` / `:provider <name>` still apply directly.
- Non-tty / `--no-color` falls back to a numbered text prompt. Reuses `clEnableRaw`/`clDisableRaw` (same raw mode as the line editor + the `[y]/[n]/[a]` gate) and `clCellWidth` for box sizing. Generic — `:model` can adopt it next.

### Fixed — display truth (the model looked dumber than it was)
- **Underscores no longer eaten in non-fenced code.** The inline markdown renderer italicized `_x_`/`*x*` with no intraword guard → `set_mode` rendered `setmode`, `write_file` → `writefile`. Now uses the CommonMark intraword rule (a delimiter glued to alphanumerics is code, not emphasis). Much of the apparent "corruption" in tool-call echoes was this, not the model.
- **Honest write chip.** `← N bytes` was the length of the result *message* string ("wrote 1456 bytes to <long path> …" ≈ 156 chars), so full writes looked like 156-byte stubs. Now echoes the real `wrote N bytes (M lines; replaced …)`.
- **Spinner color** tracks the active theme accent (consistent per turn) unless a style is pinned in the rc.
- **`mithraeum` theme matched to the brand.** The gold was too light/desaturated (`220,188,124`) → read as a dull yellow-green. Retuned to the canonical palette shared with the editor + website: gold `#b89656` (184,150,86), success-green to olive phosphor `#7a8a3a` (122,138,58), body text to bone `#c8c2b2` (editor fg). The agent now matches `hake` and the site.
- **"oracle" → "model".** The spinner label `consulting the oracle` is now `consulting the model` — the local model is a model, not a deity.

### Added — Claude-Code-style tool permission prompts (every provider, every model)
- **Per-tool-call approval** at the single `hkExecTool` dispatch chokepoint, so it covers every provider (Anthropic, ollama, local `mithraeum`) and every tool-call path (prose `<tool>`, Claude-Code `<invoke>`, OpenAI function-calling). Answers: **`[y]` once · `[n]` no · `[a]` always (this session)**.
- **Scoped "always (this session)":** `read_file`/`list_dir` grant reads under the project for the session; `write_file` grants writes under the project; `run_shell` grants only the **exact command string** (no blanket per-binary allow — `git`/`npm` stay gated, since they bite when misused). In-memory, cleared on exit (not persisted).
- **Deny (`n`)** returns `error: user denied tool '<x>' …` as the tool observation, so the model adapts instead of crashing or retry-looping.
- **`:auto on|off`** (persisted) and **`--yolo`** flag bypass all prompts (default **off** = prompt).
- `read_skill` stays trust-free (no prompt) — user-installed, sandboxed to `~/.hako/skills`.
- Non-interactive (`-p` / `--pipe` / piped stdin) **auto-denies** (cannot prompt) with an actionable error.

### Fixed — dogfooding blockers (caught live)
- **Empty/truncated responses from a tiny `max_tokens`.** A low cap (e.g. `ai_max_tokens=48`, set as a local-speed knob) truncated tool calls mid-XML → unparseable + display-suppressed → looked like an empty response. Now **floored to ≥1024 whenever tools are enabled** (Anthropic, ollama, and mithraeum subprocess paths).
- **Tool-gate default OFF.** The keyword heuristic stripped the tools schema on legit requests ("make a python program" has no keyword) → model couldn't use tools, just chatted code. The per-call permission prompt is the real guard now; `:toolgate on` restores the old behavior.
- **Provider switch keeps a valid model.** `:provider anthropic` no longer carries a local model id (`hako-sho-stock`) into the request → was 404 `not_found` → empty stream. Switching now auto-selects a sane default for the new provider (anthropic→claude-haiku, mithraeum→hako-sho, openai→gpt-4o-mini, gemini→flash, groq→llama-3.3) when the carried model doesn't fit, and announces it. Startup state-load is untouched (saved models preserved).
- **Streaming empty-stream error surfaces the body** (first 180b) so auth/404/etc. are visible instead of a bare "Empty stream".
- **`hkExtractJsonObject` / `hkExtractRawJsonArray` whitespace tolerance** — matched only `"key":{`/`"key":[` (no space), breaking on pretty-printed JSON; now tolerant like `hkExtractJsonString`.

### Changed / Removed
- **Removed `write_file` staging** (`ai_autowrite=0` → `.hako-pending` preview). Approved writes land **immediately** on `[y]`. The `ai_autowrite` state key is renamed **`ai_auto_approve`** (old key ignored → safe default of prompting).

### Internal
- New session allow-set (`hkAllowKind` / `hkAllowRule` + `hkAllowHas` / `hkAllowAdd`) and `hkToolApproval`, reusing `hkExtractJsonString` / `clStopAnim` / global `G_AI` / theme tokens. Prompt runs on the AI worker thread — safe: main is parked in `pthread_join`, and the raw-mode line editor restores cooked mode on every return before submit. Builds `-Wall` (plain) + `-Wall -Wextra` + ASan/UBSan clean. Splice/match/reindent helpers unit-tested under ASan/UBSan.
- **Live-verified on the i3/8GB box (sho, 3B, `hakm` subprocess):** `edit_file` + `edit_lines` e2e (read → indent-tolerant edit → tab preserved → stop); the over-run re-dump guard; deny→observation through the permission gate. MCP `tools/call` verified live in the 06-11 stretch.

## [v0.1.8] — 2026-06-03

### Changed — local models run via the `hakm` SUBPROCESS (in-process link REVERSED)
- **`hkMithraeumChat` now spawns `hakm <model.mlf2> --chat-stdin` one-shot per turn** and reads the reply off stdout. No in-process link, no `-DHAKO_HAVE_HAKM`, no ollama, no server, no daemon. The agent finds the engine CLI via `hkFindHakm()` (`~/.hako/bin` → PATH).
- **Why the reversal:** v0.1.7 linked `libhakm.a` in-process behind `-DHAKO_HAVE_HAKM`. A plain `make`/`make install` (no flag) shipped an engine-less `hako` → MITHRAEUM fell through to the ollama curl path → "empty response" (recurred twice). The subprocess path is compiled into every plain `make`, so it can't regress.
- **Build: plain `make` is the agent.** `make hakm` now builds+installs the *standalone* engine CLI to `~/.hako/bin/hakm` (no longer an engine-linked agent). The hakm binary ships separately from `mithraeums/hako`.
- **Provision** — relocate misplaced weights into `~/.hako/models/`, `:pull <tier>` from HuggingFace (`mithraeum` acct, 404s gracefully until uploaded), prompt-then-pull on a `:model` switch to an uninstalled tier.

## [v0.1.7] — 2026-06-02

### Changed — `mithraeum` provider ran the native engine IN-PROCESS (no ollama) — *reverted in v0.1.8*
- **The `mithraeum` provider no longer spoke ollama HTTP.** It linked the hako engine (`libhakm.a`) and ran the model **in this process** via `hakm_chat`. Zero subprocess / socket / server / ollama. The earlier "hakm-server v0.1.7 port" plan was dead — superseded by the in-process engine. *(This in-process link was REVERSED in v0.1.8: the gated build kept shipping engine-less binaries.)*
- **Build: `make hakm`** — linked `../hako/engine/libhakm.a` + `-DHAKO_HAVE_HAKM`. Plain `make` built but omitted the engine, so the shipped asset had to be the `make hakm` build. Endpoint sentinel: `hakm://in-process`.
- **Send path intercepted** — `hkMithraeumChat` built `hakm_msg[]` from `data->messages`, ran `hakm_chat`, fed the reply into the prose-XML tool loop. All under `#ifdef HAKO_HAVE_HAKM`.

### Added — filesystem model resolution + graceful fallback
- **Model id → `~/.hako/models/<id>.mlf2`.** `clDetectKoiDefault` + `:models` now scan `~/.hako/models/*.mlf2`, NOT `ollama list` / `/api/tags`. Preference: koi > koi-mini > sho; `-v*` over `-stock`. (`clDetectKoiDefault` keeps an ollama-list fallback only when no local `.mlf2` exists.)
- **Graceful weight fallback** — if the configured model has no weights, `hkMithraeumFirstAvailable` picks the first installed `.mlf2` (prefers sho), warns, repoints `E.ai_model`, `hkSaveSession()`. Fixes the stale per-project `ai_model=hako-koi-*` "no such file" crash.

### Notes
- `AI_PROVIDER_OLLAMA` stays as a SEPARATE optional provider (run qwen3.6 via ollama). Only the hako-models path is ollama-free.
- Engine perf (in `mithraeums/hako`): int8 dot path → ~2.25 tok/s on the 3B (Intel i3).
- Windows ships plain `make` (cloud-only; engine uses POSIX `mmap`, MinGW lacks `sys/mman.h`).

## [v0.1.6] — 2026-05-25

### Added — mithraeum provider (real, distinct from ollama)
- **`AI_PROVIDER_MITHRAEUM`** — distinct enum, displays as `mithraeum` in the status chip (was aliasing to `ollama`). Wire format = ollama-compat HTTP for v0.1.6 (port 11434), swaps to native `hakm-server` port in v0.1.7. Aliases: `:provider mithraeum` / `hakm` / `koi`.
- **Force prose tool mode for `MITHRAEUM`.** Small local models (3B/7B-class) can't reliably emit OpenAI `tool_calls` JSON. The agent suppresses the `tools` field in the request, prepends the `REACT_PROMPT` (XML tool schema) to the system prompt, and parses `<tool>`/`<invoke>` blocks from prose. Symmetric with the existing Anthropic OAuth path.
- **Local-hako auto-default** now sets `MITHRAEUM` (was `OLLAMA`). Display reads "&lt;tag&gt; detected, defaulted to local hako via mithraeum provider."
- **`HK_IS_OLLAMA_WIRE(t)` macro** — wire-format-equivalence helper so MITHRAEUM stays in sync with OLLAMA branches across `hkSessionCostUSD`, `hkFreeTierLabel`, no-key gate, `is_ollama` streaming detection.
- **Toolmode help text** renamed `:toolmode native|react` → `:toolmode native|prose`. `react` and `xml` kept as accepted aliases for backward compat.

### Fixed — `aiExtractStringValue` `\uXXXX` handling
- Was passing `<` etc. through literally. Qwen via ollama JSON-escapes ASCII chars like `<` as `<`, which made the prose tool parser miss every `<tool>` block. Now decodes to BMP UTF-8 (1-3 bytes) so `<tool>`/`<invoke>` blocks parse correctly. Also adds `\r` / `\b` / `\f` escapes that were dropped.

### Added — naming + storage rename (BREAKING)
- **Project rename: `hakoCLAW` → `hako-code`.** Repo renamed `mithraeums/hakoCLAW` → `mithraeums/hako-code` (GitHub auto-redirects old URL). Binary renamed `hakoc` → `hako`. Source file `hakoCLAW.c` → `hako.c`. Macros `CLAW_*` → `HAKO_*`. Banner / status / help / OSC title all updated. Brand kanji 爪 (claw) → 函 (hako, box).
- **Home dir rename: `~/.hakoc/` → `~/.hako/`** with one-shot auto-migrator on startup (`hkMigrateHakocToHako`). If old dir exists and new does not, `rename(2)` it and print a single-line notice. Credentials, per-project state, sessions, history all move transparently.
- **Config file: `~/.hakocrc` → `~/.hakorc`** (caught by the same path-rename sweep).
- **Local-hako auto-default.** On startup, if no provider is configured AND any `hako-*` model is present in local `ollama list`, default to it (`provider=mithraeum`, `endpoint=http://localhost:11434`). Preference: koi > koi-mini > sho, fine-tunes over stock-wraps. Today picks `hako-sho-stock` / `hako-koi-mini-stock`. Pre-empts the first-run wizard for the common case of "I already pulled a model."

### Fixed — Anthropic OAuth tool calls actually work
Anthropic added server-side validation on 2026-04-04 that breaks naive OAuth piggyback. After many iterations:
- **`system` field as array of content blocks** — first block must equal EXACTLY `You are Claude Code, Anthropic's official CLI for Claude.` Single-string `system` is rejected with 400. Block 2 carries the actual agent instructions but avoids any identity flip ("You are hako-code…" → model refused tools). Block 2 now leads with Claude-Code-aligned "interactive CLI tool" framing.
- **Claude Code fingerprint headers** — `User-Agent: claude-cli/1.0.40 (external, cli)` + `x-app: cli` + `anthropic-beta: oauth-2025-04-20`. Missing UA / x-app → tool_use blocks silently stripped from response.
- **Force `prose` toolmode for OAuth Anthropic** — even with everything above, the native `tools` array field gets stripped server-side. Workaround: drop the field entirely, ship the ReAct-style tool schema in the system prompt, parse `<tool>` or Claude Code's native `<function_calls><invoke>` blocks from the response. No more tool-gate game.
- **Claude Code XML parser** — accepts the native format Claude emits under OAuth: `<function_calls><invoke name="X"><parameter name="K">V</parameter></invoke></function_calls>`. Tool name aliases: `create_file`/`Write` → `write_file`, `Read` → `read_file`, `LS` → `list_dir`, `Bash` → `run_shell`.
- **Streaming branch was bypassing the tool parser** — fixed. Streamed `acc` is now scanned for tool blocks after stream ends, observations pushed back as user turns, loop continues.
- **Hide XML from display** for OAuth Anthropic — buffered render strips `<function_calls>…</function_calls>` and `<tool …>…</tool>` blocks before printing the assistant's prose.
- **`write_file` JSON-unescaped content** — escapes like `\n` and `\"` were being written as literal characters. Now passes through `hkJsonUnescape` so files get real bytes.

### Fixed — Misc
- **Tool gate keyword list** — dropped `"/"` (matched every URL), removed bare verbs `make`/`build`/`compile`/`test`/`fix`/`patch`/`add`/`rm`/`mv`/`cp` that caused reflexive shell invocations on plain conversational typing. Kept extension-based + explicit verbs.
- **Wizard cred-restore** — if `~/.hako/credentials` already has an entry for the picked provider, restore silently instead of forcing fresh OAuth.
- **Ghost text scope** — only fires for slash/colon commands with single unambiguous match; no more noise on prose.

### Added — storage layout (CC-style)
- `~/.hako/projects/<encoded-cwd>/` is now the per-project state root. Trust marker, session state, and **per-session jsonl files** (one file per session, CC pattern) all live here. The encoded cwd format mirrors Claude Code: `/Users/x/y` → `-Users-x-y`.
- `<cwd>/.hako/` only ever contains `HAKO.md` (project context, like `CLAUDE.md`). Written by `hkGrantProjectTrust` on first trust grant.
- `HAKO.md` loaded into the system prompt as a `# HAKO.md (project context)` block, after skills.
- `clEnumerateSessions` now `readdir`s the sessions dir instead of scanning a shared history file.

### Added — theme system
- **`:theme <name>` cmd** with 4 presets (`mithraeum` default, `claude`, `nord`, `mono`). Persisted in `~/.hakorc` as `theme=<name>`.
- **Theme color tokens** indirect (`TH_USER` / `TH_AI` / `TH_TOOL` / `TH_OK` / `TH_ACCENT` / `TH_META` / `TH_GHOST`) so swap propagates to spinners too.
- Improved Mithraeum palette: warmer gold for user (`#d4b168`), richer paper for AI (`#eae3d4`), sage success (`#94ac78`), brighter `TH_META` (`#a49888`) so dim secondary text stays readable.

### Added — hybrid sigil rendering
- USER: `›  ` (was `▌ `). AI: `◆  ` (was `▌ `). ERR: `!  ` (was `✗ `). SYS: `·  ` (was `  `). Sigils carry turn boundaries; turn separator rule removed.
- Status footnote compacted: `haiku-4-5-20251001·t3·↑92↓1·sub·4.9s`. Strips `claude-` / `gpt-` / `gemini-` prefix.

### Added — first-run wizard + banner box
- `clFirstRunWizard` triggers when no provider/key/oauth configured. Six-option menu (anthropic / github-copilot / github-models / openrouter / ollama / skip). Pre-checks credentials map → silent restore if already logged in.
- Banner box (`╭─╮ │ ╰─╯`, accent-bordered) auto-sizes to max(logo width, status row widths) + 4 padding so long model names never bust the right border. Medium + tiny outline logos by terminal width.

### Added — inline ghost-text autocomplete
- Slash/colon commands only. Single-match prefix → dim suggestion past cursor. TAB accepts (fish-style).

### Removed
- Character mascot system (`mascot_lines`, `--mascot`, `CL_DEFAULT_MASCOT`, `clLoadMascot`).
- Wide logo + scan-line glow animation (`CL_LOGO_WIDE`, `clShowLogo`). Medium + tiny remain.
- Animated splash. First-run wizard is now plain text.
- Banner figlet (`CL_FIGLET_HAKO`, `CL_FIGLET_CLAW`), `# NEW` / `# TIPS` blocks, daily tip rotator.
- `:history local | global` subcommands (single canonical per-session log path now).
- `<cwd>/.hako_history` opt-in file.

### Fixed — Session 13 (live-test iteration)
- **Tool name aliases — expanded + case-insensitive** (`hkExecTool`). Adds 20+ variants: `bash`/`shell`/`sh`/`exec`/`run`/`run_command` → `run_shell`; `ls`/`list_files`/`list`/`dir`/`LS` → `list_dir`; `read`/`view`/`cat`/`open_file`/`Read` → `read_file`; `create_file`/`write`/`edit`/`edit_file`/`str_replace`/`str_replace_based_edit_tool`/`str_replace_editor`/`text_editor`/`text_edit`/`Write` → `write_file`. Lowercase `bash` was the most common live-test miss.
- **Param-name aliases** — per-tool fallback so model's preferred key name resolves: path accepts `path`/`file_path`/`filename`/`directory`/`dir`; cmd accepts `cmd`/`command`/`shell`/`script`; content accepts `content`/`file_text`/`new_str`/`text`/`body`/`data`. Claude Code's `Bash` uses `command`, its text editor uses `file_text` — both now resolve first try.
- **`write_file` error split** — was `error: missing path or content` regardless of which was absent; now distinct messages per missing field.
- **`list_dir` default to `.`** when path omitted — bare `<invoke name="LS"></invoke>` now lists project root instead of erroring.
- **`hkRunShellCapture` rewritten** — old `sh -c "..."` wrapping mangled cmds with embedded quotes, heredocs, multi-line. New flow writes cmd to `/tmp/hako-cmd-<pid>.sh` and execs that. Also JSON-unescapes cmd before exec (was leaving literal `\n` `\"` from the model's JSON, broke every heredoc). Empty output with nonzero exit reports `(no output, exit code N)`.
- **OPENAI + OLLAMA wires drop `system_prompt` — fixed.** Pre-existing latent bug: Anthropic was the only wire reading `data->system_prompt`. Splice `{"role":"system","content":...}` at head of `messages[]` for OPENAI + OLLAMA branches. Restores `BASE_PROMPT` / `REACT_PROMPT` / skills / `HAKO.md` to Copilot / GH Models / OpenRouter / Gemini / Ollama / koi.
- **HAKO.md loader hardened** — binary guard (NUL or control char in scan window → skip + warn), truncation warning when file size > 200KB cap.
- **Legacy `<cwd>/.hako/{trust,state,history}` warn** on startup (skipped in pipe mode). v0.1.6 moved per-project state to `~/.hako/projects/<enc>/`; old files are silently ignored — now flagged with a `rm` suggestion.
- **Error chip rendering** — `TH_ERR` switched from truecolor rust (`38;2;192;88;64`) to bold 16-color bright red (`1;91`). Old SGR was rendering as a full-width reverse-video bar in tmux/tty without truecolor passthrough (`✗ error: ...` text invisible inside the bar). All 4 themes updated.
- **Banner box auto-sizes correctly** — width calc now measures rendered cell width via `clCellWidth` (formerly used `strlen`, undercounting multibyte `·` separators). Box also truncates any over-long row with `…` instead of wrapping to next line. Session id dropped from status line (visible via `:sessions`).
- **Stray child tags in OAuth Anthropic stream** — `<parameter>`, `<observation>`, `<invoke>` now stripped from rendered prose. Model occasionally emits fake `<observation>` blocks echoing what it expects the system to reply with.
- **Pre-tool prose suppression** — when iteration's response contains a tool call, prose is dropped entirely; the post-observation iteration carries the real summary. Matches Claude Code's chip-first ordering; eliminates the "Done!" → chip "lie" sequence.

### Added — Session 13
- **Cached env probe** in system prompt (`hkLoadSkills`). At session start runs `command -v` on `python3`/`python`/`node`/`deno`/`bun`/`ruby`/`perl`/`go`/`cargo`/`rustc`/`make`/`gcc`/`clang`/`java`/`git`/`curl`/`wget`/`jq` and emits an `# ENVIRONMENT` block. Cuts the `python` → `python3` retry round-trip on macOS.
- **Ollama perf** — `keep_alive: 30m` keeps model resident between turns (skips cold-load), `num_predict` caps generation. Big win on local koi turns.
- **ORDERING + HALLUCINATION rules** in OAuth Anthropic system prompt + REACT_PROMPT. Tells model: emit tool call first, never claim success before observation, prefer `write_file` over bash heredocs.

### Notes
- **Bloat budget bumped 6000 → 8000.** Drivers above + headroom for v0.1.6 polish. Source ~6360 LOC end of session 13.
- OAuth refresh-token rotation (per-turn `clOAuthEnsureFresh`) already covers Anthropic + Copilot since v0.1.5 — no change this release.
- Existing users: old `<cwd>/.hako/{trust,state,history}` files are ignored — startup now prints a one-liner pointing at `rm`.
- **hako via Ollama** — `hako-sho-stock` (Qwen2.5-Coder-3B + hako wrap) and `hako-koi-mini-stock` (7B) verified working through the `:provider mithraeum` path; the mithraeum alias routes to ollama until the v0.1.7 `hakm-server` direct wire.

## [v0.1.5] — 2026-05-20

### Added — auth
- **Anthropic OAuth (Claude Pro / Max subscription)** — `/login anthropic` opens `claude.ai/oauth/authorize` (PKCE S256, manual code paste), exchanges at `console.anthropic.com/v1/oauth/token`, stores access + refresh in cred store. API calls send `Authorization: Bearer` + `anthropic-beta: oauth-2025-04-20` instead of `x-api-key` — bills against the user's Claude subscription, not pay-per-token. Auto-refresh per turn when expired. Lifts Claude Code's public client_id; `CLAW_ANTHROPIC_CLIENT_ID` env overrides. PKCE challenge via `openssl dgst -sha256 -binary | openssl base64` shell-out.
- **`/login anthropic-api`** — paste flow for users with a regular Anthropic API key (separate from subscription).
- **GitHub Copilot OAuth (Pro / Business)** — `/login copilot` runs GitHub device flow w/ VS Code Copilot's public client_id, exchanges the GH access token at `api.github.com/copilot_internal/v2/token` for a short-lived Copilot session token (~25 min). Calls hit `api.githubcopilot.com/chat/completions` (OpenAI-compat shape) with `Editor-Version` + `Copilot-Integration-Id: vscode-chat` headers. Bills against Copilot subscription. Auto re-exchange via `clOAuthEnsureFresh` per turn.
- **GitHub Models OAuth** — `/login github-models` device flow (gh CLI public client_id, broad scope). GH token used directly as Bearer against `models.inference.ai.azure.com/chat/completions`. Free for any GitHub user, rate-limited. OpenAI-compat shape.
- **OpenRouter PKCE** — `/login openrouter` binds 127.0.0.1 loopback (ports 1456–1499), opens `openrouter.ai/auth` with code_challenge, exchanges at `api/v1/auth/keys` for a user-scoped OR API key. macOS / Linux. `openrouter-api` for paste-existing-key.
- **Per-provider obfuscated credential store** — `~/.hako/credentials` (INI of every logged-in provider's `api_key` / `oauth_refresh` / `oauth_expires_at`). XOR-folded with a 32-byte machine-bound key, base64'd, mode 0600. Header magic `CLAWCREDv1`. Not real encryption — defeats casual `cat` / `grep`.
- **Mid-chat provider swap continuity** — `/provider X` snapshots outgoing provider's secrets, restores incoming's, and flattens raw=1 / raw=2 tool messages so the conversation survives wire-format swaps.
- **`/accounts`** — lists saved logins (key/oauth + active marker).
- **`/logout [<provider>]`** — wipes one provider's credentials.

### Added — discovery + workflow
- **`/providers`** — grouped catalog of every provider (OAuth / Local / Pay-per-token) with `◎` (active) and `*` (saved login) markers.
- **`/models`** — Ollama-type providers: live `/api/tags` (+ `◎` on the active model). Other providers: curated suggestion list per provider (Claude/Sonnet/Opus models for anthropic, gpt-4o/o1 for openai, gemini-2.5-* for gemini, etc.).
- **`/retry`** — re-send last user message after dropping the trailing AI turn(s).
- **`/edit`** — pop last user message back into the prompt buffer for tweaking (line editor pre-fill via `cl_preset_input`). Then resend.
- **`/undo`** — drop last AI turn (history + API stack), keep user msg.
- **TAB completion** in the termios line editor — slash commands + provider names after `/login` / `/provider` / `/logout`. Single-match auto-completes with trailing space.

### Added — ReAct fallback for non-native models
- **`/toolmode native|react`** — react mode injects a pseudo-XML tool schema in the system prompt and parses model responses for `<tool name="X">{...}</tool>` blocks. Each block is executed and the result appended as a `<user>` turn wrapped in `<observation tool="X">...</observation>`. Loop continues until the model emits a plain-text final answer. Works with ANY instruct-tuned model (Mistral 7B, Phi-4, DeepSeek-R1 distills, Gemma, smaller Llama variants), unblocking models whose GGUF builds don't honor Ollama's `tools:[]` field. Persisted in state.

### Added — observability + cost
- **Cost tracking** — per-provider USD/M-token price table (Claude family, GPT-4o family, Gemini Pro/Flash, DeepSeek, Mistral, Grok). `/usage` shows estimated session $. `/usage reset` zeros counters. Anthropic OAuth → `$0 (Claude subscription)`. Ollama → `$0`.
- **Status line gets cost + latency** — `· $0.0042 · 1.2s` for paid; `· sub` for Anthropic OAuth; `clWallMs()` helper tracks turn duration.

### Added — rendering
- **Tool category glyphs** — `◎` read · `✎` write · `❯` shell · `▸` default (ASCII fallback on mono).
- **Fenced code blocks** — opener/closer rendered as hairline rule; interior lines get bronze gutter (`▎`) + chalk text. Cross-line state via `cl_in_codefence`.
- **Inline markdown** — `**bold**`, `*italic*` / `_italic_`, `` `code` ``, `#/##/###` headings, `>` quote, `-`/`*` bullet. ANSI only on TTY.
- **Error glyph** — system lines starting with `Error`/`error` render `✗ ` in rust.
- **Ollama crash diagnostic** — actionable hints on `model not found` / OOM / runner-terminated instead of raw hex.

### Added — misc
- **Ollama cloud provider** (`ollamacloud` / `ocloud`) — points at `https://ollama.com`. Bearer when key set.
- **Auto tool-gating** (`/toolgate on|off`, default on) — drop tool schema when user msg has no tool-keyword. Stops small models hallucinating tool calls on greetings.

### Fixed
- **`hkBuildToolsSchema` JSON escape** — descriptions run through `hkJsonEscapeInto`. Closed Session 4 soft note.
- **Anthropic OAuth User-Agent** — token exchange + refresh POSTs now send `hako-code/<version> (Claude OAuth client)` to avoid generic `curl/8.x` rate-limit triggers.
- **Duplicate `tool_call_id` 400 from OpenAI-compat providers** — gpt-4o on GH Models free tier (and other small models) sometimes emit the same `tool_call_id` multiple times in one `tool_calls` array. `hkFnToolExecAll` now tracks seen ids per turn and skips dupes so we don't push duplicate tool replies (which the API rejects with `Invalid parameter: Duplicate value for 'tool_call_id'`).
- **`:` commands routed to LLM as prompts.** REPL gate at `clRepl` only checked `line[0] == '/'`, so `:help` etc were sent to the model. Gate now accepts both prefixes; pipe mode already worked because it routes via JSON `cmd` field.
- **Anthropic streaming three-way mismatch.** Body's `"stream":true`, curl flags (`-sN` + `accept: text/event-stream`), and the response parser's SSE-mode gate were keyed off different predicates. Unifying them onto `oauth_anth || (E.ai_stream && !(E.ai_tools_enabled && hkProjectTrusted()))` fixes both directions (SSE response into JSON parser = "empty response", JSON response into SSE parser = nothing extracted). Anthropic OAuth endpoint streams unconditionally — force stream when `ai_oauth_provider == "anthropic"`.
- **Streamed text deltas weren't JSON-unescaped.** SSE `content_block_delta` extracted via `hkExtractJsonString` returned raw JSON-encoded substring with literal `\n` `\"` etc. Now runs through `hkJsonUnescape` before append/print.
- **Anthropic OAuth URL hidden in iSh / headless** — `clOAuthAnthropic` now `aiAddHistory`s the authorize URL explicitly before calling `clOpenUrl`, so users on iSh / SSH / headless can copy-paste into a browser.
- **`hkExtractJsonString` / `hkExtractJsonInt` were brittle to pretty-printed JSON.** Both built strict no-whitespace patterns (`"key":"`), missing `"key": "value"` with spaces between `:` and the value. Anthropic's OAuth token endpoint returns pretty-printed JSON — every successful `:login anthropic` exchange (with valid access_token + refresh_token + expires_in) was misreported as `OAuth: exchange failed (no access_token)`. Both extractors now accept arbitrary whitespace around the colon. **This bug masked all live OAuth testing**; the "rate-limited" + "session-expired" diagnoses from earlier in v0.1.5 dev were red herrings caused by this — the underlying flow was working from the first attempt.

### Changed
- **`:` is now the primary command prefix.** `:help` `:providers` `:models` `:login` `:retry` `:edit` `:undo` `:q` etc. Mirrors vim and the hako editor's command line. `/` retained as legacy alias — both work, TAB completion accepts either and preserves whichever was typed.
- **`:q` quits** (alongside `:quit` and `:exit`).
- **Cost display rework for free / sub / local tiers.** Status line now shows `· sub` (Anthropic OAuth, Copilot OAuth), `· free` (GH Models OAuth), `· local` (Ollama on localhost), `· ollama` (Ollama cloud), or `· $0.0042` (paid). `:usage` cost line gets matching labels: "bundled in subscription" / "free tier (rate-limited)" / "$0 (local)" / `$X.XXXX estimated`. Token counters (`↑in ↓out`) shown on every turn regardless.

### Added
- **First-launch hint** — when REPL boots with no provider/key/endpoint configured, prints `:providers` / `:login <name>` / `:login ollama` discovery cue.

### Removed
- **Pre-registered OAuth flows** — Gemini device flow, GitHub Models device flow (replaced by GH-CLI client_id), OpenRouter PKCE (replaced by clean re-add) all stripped from earlier WIP. Strategy shift: only piggyback flows where providers ship public first-party client_ids (Anthropic, GitHub Copilot, GitHub Models, OpenRouter).
- **Plaintext secrets in state files** — `ai_api_key` and `ai_oauth_*` no longer written to `~/.hako/state` or per-project state. All secrets live in `~/.hako/credentials` (obfuscated). Legacy state keys migrate on first launch.

### Notes
- **Bloat budget revised: 5000 → 6000 LOC.** Source now ~5800 LOC. Budget bumped this release; further trim work deferred to v0.1.6.
- **ChatGPT Plus piggyback rejected for v0.1.5.** Custom `/backend-api/conversation` wire format + Cloudflare-tier anti-bot fingerprinting + OpenAI ToS gray-zone + no tool-calling on backend = cost > benefit. May revisit as `v0.1.6-experimental` flag.
- **Buddy compatibility note:** Anthropic open-sourced `claude-desktop-buddy` (ESP32-S3 BLE companion for Claude Desktop). claw could implement the same BLE approval protocol as a future module — physical approval gateway for `write_file` / `run_shell`. Not in v0.1.5; queued post-tag.

### Pending before tag
- Live smoke: `/login anthropic` against Claude Pro/Max (debugging session-expired error — likely code-burn timing).
- Live smoke: `/login copilot` against Copilot Pro account.
- Live smoke: `/login github-models` against any GH account.
- Live smoke: `/login openrouter` PKCE loopback.
- Live smoke: ReAct mode with a local Ollama model (qwen2.5:7b suggested for Intel iMac).

## [v0.1.4]

### Added
- **`--pipe` mode** — JSONL I/O over stdin/stdout for hako editor integration. Hako spawns `hako --pipe` once per Rei pane, sends `{"type":"prompt"|"slash"|"quit"}`, receives `{"type":"init"|"message"|"tool_start"|"tool_end"|"done"|"error"}`. No REPL UI in pipe mode — events stream as one JSON object per line. Enables editor to delegate the entire agent loop without embedding the curl / tool / provider layer in `hako.c`.
- **Mithraeum palette by default** — `ANSI_USER/AI/SYS/ERR/TOOL` rewritten as 24-bit truecolor (gold / paper / dim chalk / rust / bronze). Matches the hako default theme + site banners + icon scratches. Falls back to dim on non-TTY (color_enabled guard unchanged).

## [v0.1.3]

### Added
- **Framed banner** — boxed startup with HAKO + CLAW figlet on the right, mascot on the left, inline `# NEW` and `# TIPS` sections. Auto-tiers LARGER / SMALLER / compact by terminal rows × cols. `--compact` forces one-liner.
- **`/models` slash** — lists installed Ollama models via `<endpoint>/api/tags`. 3s timeout; clear hint when daemon unreachable.
- **Terminal title brand** — sets `爪 hako-code` via OSC 0 on REPL entry, cleared on exit. Skipped in one-shot mode.

### Fixed
- **Gemini `INVALID_ARGUMENT` on tool turns.** Root cause: OpenAI/Gemini-compat tool flow dropped `tool_calls` from the assistant message and omitted `tool_call_id` on each tool reply. Strict validators 400-reject. `hkFnToolExecAll` now preserves both; added `aiPushMessageBody` (raw=2 message serializer) + `hkExtractRawJsonArray` helper.
- **Ollama empty-response after provider swap.** `hkApplyProviderAlias` was guarded by `if (!E.ai_endpoint)` — switching gemini→ollama left endpoint at `generativelanguage.googleapis.com`, so requests POSTed to Google. Now always swaps endpoint on switch. Added `http://localhost:11434` default for `ollama` / `local` / `koi`.
- **Windows / cross-platform read/write** — `hkReadFileAll`, `write_file` staging + commit, `hkSaveSession` reads use `"rb"` / `"wb"` for byte-exact round-trips (no CRLF stripping on Windows).
- **`list_dir`** marks directories with a `/` suffix so the model can tell them apart without a stat follow-up.

### Hardened
- **iSh skill loader:** bounded `fread` (terminate at `got`, not `sz`), checked `realloc` (no leak on failure), 4 MiB cumulative skill-prompt cap.

### Icons
- New mithraeum-aesthetic SVG (`icon/hako-code.svg`): kanji `爪` on void with gold corner ticks, dashed spring accent, rust claw scratches, ordo footer.
- `make icons` target regenerates `.icns` / `.ico` / `.png` / iconset from the SVG. Falls back to Python PIL for `.ico` when ImageMagick missing.

## [v0.1.2]

### Added
- **Termios raw line editor.** Cursor keys (← → Home End), readline-style chords (^A ^E ^U ^K ^W ^L), backspace/delete at cursor, ^C cancel, ^D EOF on empty.
- **Persistent input history** at `~/.hako/input_history` (last 500 entries, dedup-adjacent). ↑/↓ navigates.
- **Multi-row aware redraw.** Long inputs that wrap past terminal width no longer desync cursor; full linenoise-style row tracking + buffered single `write()`, hidden cursor during redraw.
- **`hako --update` self-updater.** Hits GH Releases API, downloads matching platform asset, verifies sha256 sidecar (mandatory, refuses on missing/mismatch), atomically replaces the binary via `rename(2)`. `--update-force` re-downloads even if same version.
- **macOS universal2 binary** (`make UNIVERSAL=1` adds `-arch arm64 -arch x86_64`). Single fat asset works on Apple Silicon and Intel.
- **Linux arm64 release** built on `ubuntu-24.04-arm` GitHub runner.
- **FreeBSD x86_64 release** built via `vmactions/freebsd-vm@v1`. Non-blocking — release publishes even if FreeBSD job fails.
- **install.sh sha256 verify** with `sha256sum` / `shasum` / `sha256` fallback chain; macOS quarantine xattr stripped post-install.
- **`LICENSE`** (GPL-3.0).
- **`CHANGELOG.md`** (this file).
- **`^R` reverse-incremental history search** in line editor. Esc/Enter exits, repeat `^R` cycles older matches.
- **Bracketed paste mode** (`\x1b[?2004h`) — multi-line pastes batch-insert without firing Enter on every newline.
- **Directory skills + `read_skill` tool.** Skill loader handles directories (load `SKILL.md` as dispatcher + inject a `<files>` manifest); `read_skill(skill, path)` reads files relative to a skill's root, path-traversal blocked, no trust gate. Enables corp-style dispatchers and any folder-of-markdown skill to run native.

### Changed
- README rewritten: quickstart up top, line editor table, platform matrix, `--update` section, philosophy paragraph.
- Asset name: `hako-code-macos.tar.gz` → `hako-code-macos-universal.tar.gz`.

### Fixed
- Cursor stuck at right edge / garbage chars when typing past terminal width.

## [v0.1.1]

### Added
- **`/login <provider>`** — opens browser to provider console, hides paste, persists key to `~/.hako/state` mode 0600.
- **Trust gate** on first run: `[y/N]` prompt with cwd shown. Untrusted = all tools refused (read_file, list_dir, write_file, run_shell). `/trust` to grant later.
- **Startup session menu** — pick new / resume / continue.
- **Provider expansion:** Gemini (Google AI Studio), Cerebras, custom, koi (placeholder for hakoAI engine, currently aliases ollama). Console URLs for `/login` browser-open.
- **Env vars** for every provider's API key (`ANTHROPIC_API_KEY`, `OPENAI_API_KEY`, `GOOGLE_API_KEY`/`GEMINI_API_KEY`, `GROQ_API_KEY`, `CEREBRAS_API_KEY`, `DEEPSEEK_API_KEY`, `MISTRAL_API_KEY`, `TOGETHER_API_KEY`, `FIREWORKS_API_KEY`, `OPENROUTER_API_KEY`, `XAI_API_KEY`) + `CLAW_API_KEY` always-wins.
- **`--debug`** flag dumps raw API responses to stderr per turn.
- **Icon:** `icon/hako-code.svg` + `icon/build-icons.sh` (rsvg-convert / imagemagick).

### Changed
- Renamed everything: source `claw.c` → `hako-code.c`, binary `claw` → `hako`, state dir `~/.claw/` → `~/.hako/`, project dir `<cwd>/.claw/` → `<cwd>/.hako/`, config `~/.clawrc` → `~/.hakorc`.
- `read_file` and `list_dir` now also require trust (was: only `write_file` / `run_shell`).
- `aiExtractResponse` rewritten — handles tool-use-only responses, walks Anthropic `content[]` array, cleanly extracts `{"error":{"message":"..."}}` for any provider.
- Better config errors: `"missing api key for X. Run /login X, or set X_API_KEY env var"` + current model + endpoint.

### Fixed
- Duplicate user echo in REPL (terminal echoes input already; store-only path used).
- Empty-response error includes first 180 bytes of raw response for diagnosis.

## [v0.1.0]

### Added
- Initial standalone release. Lifted entire AI subsystem from `hako.c` (~2340 LOC).
- Provider resolution: Anthropic native, Ollama native, OpenAI function-calling + 7 aliases (deepseek/mistral/together/fireworks/openrouter/xai/grok).
- Tools: `read_file`, `list_dir`, `write_file` (with `ai_autowrite` staging), `run_shell` (10s timeout).
- HTTP layer (libcurl via popen + SSE parser).
- Tool loop: `hkFnToolExecAll` — Anthropic content-array + fn-calling with 6-iteration cap.
- Pthread worker for AI requests; `data->lock` mutex.
- Session/state save+load with 7-day resume rule.
- History JSONL log + tail loader rebuilding API stack.
- Skills loader (`~/.hako/skills/*.md` injected into system prompt).
- Slash commands: `/sessions /resume /session /usage /provider /model /help /clear /history /skills /tools /trust /quit`.
- ANSI-colored REPL with role bars, dim system, yellow tools, red errors.
- 8 spinner animations × 12 thinking labels, pthread-driven, joined cleanly before output. `--anim` pin / `anim_style=` config.
- Mascot from hako (default ghost), `--mascot <path>` for custom.
- Cross-OS Makefile (macOS / Linux / Windows-MinGW).
- `install.sh` curl one-liner.
- 3-OS release workflow gated on `v0.1*` tags + `v[1-9]*`.
