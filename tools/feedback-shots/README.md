# Feedback screenshots

Report feedback can attach a screenshot (docs/spec/services.md, SVC-109 to SVC-112). When the feedback is sent, the
program uploads the PNG to this Cloudflare worker at `https://shots.stardraft.app` and puts the picture's address in the
GitHub issue. The worker stores the pictures in the R2 bucket `stardraft-feedback-shots`.

What the worker serves (`worker/src/index.js`):

- `POST /`: a PNG (`Content-Type: image/png`, at most 3 MB, the PNG signature at its start) with
  `Authorization: Bearer <issues token>`. The answer is `201` and `{"url":"https://shots.stardraft.app/<name>.png"}`.
  The name is 32 random hex digits (128 bits). An address can upload 10 pictures a minute.
- `GET /<name>.png`: the picture, as `image/png`, with a cache time of one year.
- Nothing else: there is no list of the pictures, and no delete.

The rules:

- The worker does not keep the issues token. The secret `TOKEN_SHA256` is the SHA-256 of the token (64 lowercase hex
  digits). The worker compares it with the SHA-256 of the request's token.
- A lifecycle rule of the bucket deletes each picture 90 days after its upload.
- All the pictures together stay under 8 GB (the free R2 storage is 10 GB): each hour the worker deletes the oldest
  while they are more than that.
- The worker keeps no request logs.

## Setup

R2 must be on for the Cloudflare account (the dashboard, R2). Then, in `tools/feedback-shots/worker`:

```
npx wrangler r2 bucket create stardraft-feedback-shots
npx wrangler r2 bucket lifecycle add stardraft-feedback-shots expire-90-days --expire-days 90 --force
python -I -c "import hashlib,pathlib; print(hashlib.sha256(pathlib.Path('../../../.issues-token').read_text().strip().encode()).hexdigest())" | npx wrangler secret put TOKEN_SHA256
npx wrangler deploy
```

The third command reads `.issues-token` (not in git) at the repository's root. With the token in the environment
variable `STARDRAFT_ISSUES_TOKEN`, use `os.environ['STARDRAFT_ISSUES_TOKEN']` in its place. A new issues token needs a
new `TOKEN_SHA256`.

A test with a small PNG (`test.png`; the token from the same file):

```
curl -sS -X POST -H "Content-Type: image/png" -H "Authorization: Bearer $(cat ../../../.issues-token)" --data-binary @test.png https://shots.stardraft.app/
```
