# OPERATIONS.md — how this work is actually driven

This file describes the *operational* setup (machines, accounts, agent harnesses) that was
deliberately kept out of the main handoff because it contains hostnames and credential **locations**.
**No secrets are stored in this repository.**

---

## 1. Roles

| Role | Tool | Model | Where |
|---|---|---|---|
**Orchestrator / reviewer** | Google **Antigravity CLI** (`agy`) | Gemini ("Neon") | Raspberry Pi |
**Worker / sub-agent** | `deepseek` wrapper (OpenRouter) | DeepSeek | Raspberry Pi |
Fallback chat | Google **Gemini CLI** (`gemini`) | Gemini Flash / Neon | Raspberry Pi |
Build machine | AOSP tree | — | GCP `aosp-build` |
Device host | `adb` / `heimdall` | — | Raspberry Pi |

The intended loop: **the orchestrator decides and reviews; the worker executes.** The orchestrator
reads the repository (`~/p600-port` on the Pi), and can call the worker as a shell tool:

```bash
deepseek "review the diff in HANDOFF.md §6 and list the three weakest claims"
```

---

## 2. Raspberry Pi — the device + agent host

```
Host      pi@raspberrypi8c              (key-based SSH, no password)
OS        Ubuntu 26.04 aarch64, 8 GB RAM, 386 GB free
Device    SM-P600 attached by USB
Repo      ~/p600-port                   (clone of github.com/tillknuesting/p600-android17-port)
Assets    ~/p600/                       (ROM, TWRP, images, backups — see AGENTS.md §4)
```

Installed:

| Tool | Version | Path |
|---|---|---|
Node.js / npm | v22.22.1 / 9.2.0 | apt |
`gemini` (Gemini CLI) | 0.71.1 | `/usr/local/bin/gemini` (npm `-g`) |
`agy` (Antigravity CLI) | 1.5.20 | `~/.local/bin/agy` |
`deepseek` (wrapper) | — | `/usr/local/bin/deepseek` |

---

## 3. Credentials — where they live (never in git)

| Credential | Location on the Pi | Used by |
|---|---|---|
Google **ADC** (`authorized_user` JSON) | `~/.config/gcloud-adc.json` (chmod 600) | `gemini` (Vertex mode) |
Vertex env | `~/.config/p600/env.sh` (sourced from `~/.bashrc`) | `gemini`, `agy` |
OpenRouter API key | `~/.config/p600/openrouter.key` (chmod 600) | `deepseek` |
Antigravity login | `agy` OAuth token store (created by `agy` on first run) | `agy` |

`~/.config/p600/env.sh` contains:

```bash
export GOOGLE_GENAI_USE_VERTEXAI=true
export GOOGLE_CLOUD_PROJECT=<project-id>
export GOOGLE_CLOUD_LOCATION=global        # gemini-4-* is only served from 'global'
export GOOGLE_APPLICATION_CREDENTIALS=/home/pi/.config/gcloud-adc.json
```

### Why ADC and not a service-account key

Service-account key creation is blocked by an org policy
(`constraints/iam.disableServiceAccountKeyCreation`) and the project owner cannot override it.
The working alternative is an **authorized_user** ADC file exported from an existing `gcloud`
login (`~/.config/gcloud/credentials.db` → `client_id` / `client_secret` / `refresh_token`).
It carries the `cloud-platform` scope and bills to the same GCP project.

---

## 4. Known limitations (verified, not guesses)

1. **Trial billing gates the good models.** Raw Vertex calls to `gemini-4-neon`,
   `gemini-3.8-flash`, `gemini-3.7-flash` succeed with `thinkingLevel: low` for short prompts, but
   any *substantive* request returns
   `403 Access requires an eligible paid billing account in a supported region`.
   Both `gemini` and `agy` hit this. **Real orchestrator work needs the GCP project upgraded to a
   paid billing account.**
2. **OpenRouter key expiry.** The key used during development expired (401 `API key expired`).
   `deepseek` needs a fresh one written to `~/.config/p600/openrouter.key`.
3. `gemini-4-pro` / `gemini-3-pro` are **not** published to this project (404).

Useful probe (cheap, tells you if credentials + model access are healthy):

```bash
curl -s -H "Authorization: Bearer $(gcloud auth print-access-token)" \
  https://aiplatform.googleapis.com/v1/projects/$GOOGLE_CLOUD_PROJECT/locations/global/publishers/google/models/gemini-4-neon:generateContent \
  -d '{"contents":[{"role":"user","parts":[{"text":"Reply OK"}]}],
       "generationConfig":{"maxOutputTokens":200,"thinkingConfig":{"thinkingLevel":"low"}}}'
```

---

## 5. First-run steps (interactive, cannot be automated)

```bash
# 1. log the Antigravity CLI in (opens a URL; complete it in your browser)
ssh pi@raspberrypi8c
source ~/.config/p600/env.sh
agy                      # follow the login prompt, then exit

# 2. refresh the OpenRouter key
printf '%s' 'sk-or-v1-...' > ~/.config/p600/openrouter.key && chmod 600 ~/.config/p600/openrouter.key

# 3. verify
deepseek "reply with OK"
agy --print "reply with exactly: OK"
gemini --skip-trust -m gemini-3.8-flash -p "reply with exactly: OK"
```

---

## 6. Driving a session

```bash
cd ~/p600-port

# orchestrator reviews the state and proposes the next experiment
agy --print "Read AGENTS.md and HANDOFF.md. State the next experiment (E1/E2/E3), what result
            would falsify the current root cause, and the exact commands an executor should run."

# worker executes something concrete
deepseek "Write a minimal ARM32 assembly /init that mknods /dev/portcache (259,11), writes
          'MARK-1' at offset 2048, and pauses. Output only the .S source."

# the executor (human or agent) builds, flashes, and reads evidence with:
./scripts/build-images.sh
./scripts/read-breadcrumbs.sh
./scripts/restore-a13.sh
```

The device workflow, safety rules and rollback paths are in **[AGENTS.md](AGENTS.md)** —
read §2 there before touching the tablet.
