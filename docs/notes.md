# Safetensors format notes

## Data section alignment
Q: What is 35,560 mod 64, and what does it mean for cache-line splits?

A: 35,560 mod 64 = 40 (35,560 = 555 × 64 + 40). That number is a file offset,
so the real address is `mmap base + 35,560`. The base is page-aligned (16 KB
pages on Apple Silicon), so the address is also 40 mod 64. Offsets inside the
data section are multiples of 64 for the tensors I checked (e.g. 311,164,928 =
151,936 × 2,048), so every tensor starts 40 bytes past a cache-line boundary.

A sequential stream of 16-byte NEON loads starting at 40 mod 64 hits offsets
40, 56, 8, 24, then repeats. Only the load at 56 spans bytes 56-72, which
crosses a line boundary. That is 1 in 4 loads, or 25%. The total number of
cache lines fetched is the same as with aligned data, so the real cost is
extra load-port work on split loads. I will measure it before treating it as a
problem.

Padding the tensors to 64-byte alignment would mean copying them into my arena.
That breaks the zero-copy mmap loader, so it is a tradeoff to benchmark, not a
free fix.

## Metal no-copy buffers
Q: Can an mmap'd tensor be passed directly to Metal's no-copy buffer?

A: Not per tensor. No-copy wrapping needs a page-aligned pointer and length
(16 KB pages here), and the data start (35,560) is not a multiple of 16,384
(35,560 mod 16,384 = 2,792). Plan: wrap the whole page-aligned file mapping as
one buffer and address each tensor by byte offset inside kernels. To verify in
the Metal phase: what alignment Metal requires for those offsets, since it
constrains kernel design. Fallback: copy into page-aligned memory.

## Tied embeddings
Q: What does `tie_word_embeddings = true` imply, and what can be saved?

A: `config.json` has `tie_word_embeddings: true`, so `lm_head.weight` and
`model.embed_tokens.weight` are the same weights. The file still stores both
(311,164,928 bytes each, at different offsets). `cmp` result on the two
ranges: **<Identical>**.

My engine has no Parameter objects, so aliasing is the loader's decision: look
up `lm_head.weight`, and if the tie flag is set, point it at the embedding
tensor's range instead of treating it as a separate tensor.

Memory: with mmap, pages that are never touched never become resident, so
aliasing saves up to 311 MB of resident memory if the second copy would
otherwise be read. Bandwidth: it saves nothing per token. The lm_head matmul
reads all ~311 MB every decoded token, whereas the embedding lookup reads one
row (2 KB). Tying removes duplicate storage, not the per-token read.