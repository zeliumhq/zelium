"""One warm-up shard's share of the compiles that the remote cache holds.

From the build graph (`siso query graph`, JSON Lines) every step that the platform's release
targets need (PlatformAdapter.roots), and of those the compiles that siso looks up in the remote
cache (PlatformAdapter.is_compile: the compile rule, run by Chromium's clang or clang-cl). Links,
Rust and the generators are never cached, so a warm-up does not ask for them; siso still runs the
generators that the shard's compiles need.

A compile belongs to shard sha256(output path) mod SHARDS + 1: the same file is in the same shard
on every Helium, the shards never overlap, and with tens of thousands of compiles each shard's
share comes out within a few per cent of the others'.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
from pathlib import Path

from .patches import WarmError

MAX_SHARDS = 64


def shard_of(output, shards):
    """The shard (1 to shards) of a compile's output path"""
    return int.from_bytes(hashlib.sha256(output.encode()).digest()[:8], 'big') % shards + 1


def read_graph(lines):
    """output -> (rule, command, inputs, implicit inputs, order-only inputs)"""
    edges = {}
    for line in lines:
        if not line.strip():
            continue
        step = json.loads(line)
        edge = (step['rule'], step.get('command', ''), step.get('inputs', []),
                step.get('implicit_inputs', []), step.get('order_only_inputs', []))
        edges[step['output']] = edge
        for extra in step.get('extra_outputs', []):
            edges[extra] = edge
    return edges


def needed(edges, roots):
    """Every step that roots need, roots included"""
    missing = [root for root in roots if root not in edges]
    if missing:
        raise WarmError(f'the build graph has no {", ".join(missing)}')
    seen, stack = set(), list(roots)
    while stack:
        node = stack.pop()
        if node in seen:
            continue
        seen.add(node)
        edge = edges.get(node)
        if edge:
            for inputs in edge[2:]:
                stack.extend(x for x in inputs if x not in seen)
    return seen


def pick(graph, shard, shards, adapter, *, roots=None, source_dir=None):
    """(this shard's compiles, stats) among the steps that the adapter's roots need

    stats: shard, shards, steps, compiles, shard_compiles (the count of every shard), and with
    source_dir (where the compiles' first inputs are relative to) shard_source_bytes.
    """
    if not 1 <= shard <= shards <= MAX_SHARDS:
        raise WarmError(f'shard {shard} of {shards}: want 1 <= SHARD <= SHARDS <= {MAX_SHARDS}')
    roots = tuple(roots or adapter.roots)
    edges = read_graph(graph)
    seen = needed(edges, roots)
    compiles = sorted(node for node in seen
                      if node in edges and adapter.is_compile(edges[node][0], edges[node][1]))
    if not compiles:
        raise WarmError(f'no compiles in the build graph of {" and ".join(roots)}')
    counts = [0] * shards
    source_bytes = [0] * shards
    mine = []
    for output in compiles:
        n = shard_of(output, shards)
        counts[n - 1] += 1
        inputs = edges[output][2]
        if source_dir is not None and inputs:
            try:
                source_bytes[n - 1] += os.path.getsize(os.path.join(source_dir, inputs[0]))
            except OSError:
                pass  # a generated source, not there yet
        if n == shard:
            mine.append(output)
    stats = {'shard': shard, 'shards': shards, 'steps': len(seen), 'compiles': len(compiles),
             'shard_compiles': counts}
    if source_dir is not None:
        stats['shard_source_bytes'] = source_bytes
    return mine, stats


def write_ninja(out_dir, targets, name='zelium_warm'):
    """A manifest that includes build.ninja and adds one phony target for the shard's compiles,
    so that siso builds them by name (-f): thousands of paths go on no command line."""
    path = Path(out_dir) / f'{name}.ninja'

    def escape(target):
        return re.sub(r'([$ :])', r'$\1', target)

    lines = ['include build.ninja\n', f'build {name}: phony']
    lines += [f' $\n    {escape(target)}' for target in targets]
    path.write_text(''.join(lines) + '\n', encoding='utf-8')
    return path
