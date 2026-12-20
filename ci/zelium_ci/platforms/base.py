"""What a platform's build is made of, as data: one PlatformAdapter per platform.

The shared modules take what differs from here (the slot prefix, siso's instance, where the proxy
listens, the release targets, how a compile and a link look in the build graph), so that a new
platform is a new adapter, not a new copy of the CI code.
"""

from __future__ import annotations

import dataclasses
import re

from .. import attest, gn_args, siso, slots


# eq=False: adapters compare and hash by identity, as the registry holds one of each.
@dataclasses.dataclass(frozen=True, eq=False)
class PlatformAdapter:
    """One platform's build, as the shared CI code needs to know it"""

    # The adapter's name, and other names it answers to.
    name: str
    aliases: tuple = ()
    # The repository whose workflows build and sign the platform's releases and caches.
    ci_repository: str = ''
    # The Helium platform repository the build starts from (a submodule of the CI repository),
    # and helium-chromium inside it.
    helium_platform: str = ''
    helium_chromium: str = 'helium-chromium'
    # The first part of the platform's slot names (slots.build_slot).
    slot_prefix: str = ''
    # The workflows that sign a build's manifests and ThinLTO caches, and a warm-up shard's.
    build_signer: str = ''
    warm_signer: str = 'warm-helium-shard.yml'
    # What a release build builds: the roots of the graph a warm-up shards.
    roots: tuple = ()
    # A compile step in `siso query graph`: its rule (fullmatch) and its command (search).
    compile_rule: re.Pattern = re.compile(r'(.*_)?(cc|cxx)')
    compiler: re.Pattern = re.compile(r'clang')
    # A link step in build.ninja (bytes), the rules of links, and what they link.
    link_edge: re.Pattern = re.compile(rb'^build (\S+): link ', re.M)
    link_rules: tuple = (b'link',)
    linked: tuple = ()
    # The ThinLTO cache archive's format.
    thinlto_format: str = ''
    # siso's REAPI instance, and where the proxy listens (siso.check_address).
    siso_instance: str = ''
    proxy_address: str = 'loopback'
    # Args a tree must have for siso to consult the cache (siso.check_gn_args).
    cache_gn_args: dict = dataclasses.field(default_factory=dict)
    # How the platform merges GN args (gn_args).
    gn_order: str = 'first'
    gn_style: str = 'compact'
    # Executables' file name suffix, and the build directory.
    exe_suffix: str = ''
    out_dir: str = 'out/Default'

    def __post_init__(self):
        if self.proxy_address not in siso.ADDRESS_KINDS:
            raise ValueError(f'{self.name}: unknown proxy address kind {self.proxy_address!r}')
        if self.gn_order not in gn_args.ORDERS or self.gn_style not in gn_args.STYLES:
            raise ValueError(f'{self.name}: unknown GN args order or style')
        object.__setattr__(self, 'cache_gn_args', dict(self.cache_gn_args))

    @property
    def helium_chromium_path(self):
        """helium-chromium relative to the CI repository's checkout"""
        return f'{self.helium_platform}/{self.helium_chromium}'

    def is_compile(self, rule, command):
        """Whether a step of the build graph is a compile that the remote cache holds"""
        return bool(self.compile_rule.fullmatch(rule) and self.compiler.search(command))

    def build_slot(self, arch, profile='official', *, pgo=True, repro=False, epoch=None):
        return slots.build_slot(self.slot_prefix, arch, profile, pgo=pgo, repro=repro,
                                epoch=epoch)

    def repro_slot(self, arch, run_id):
        return slots.repro_slot(self.slot_prefix, arch, run_id)

    def signer_identity(self, workflow=None, ref=attest.MAIN):
        """The certificate identity of the platform's signing workflow (build_signer) on ref"""
        return attest.workflow_identity(self.ci_repository, workflow or self.build_signer, ref)

    def attest_policy(self, workflow=None, ref=attest.MAIN, **kwargs):
        """An attest.Policy for files that workflow (build_signer) signed on ref"""
        return attest.Policy(self.ci_repository,
                             cert_identity=self.signer_identity(workflow, ref),
                             source_ref=ref, **kwargs)

    def siso_flags(self, mode, address=None, *, instance=None, jobs=None):
        return siso.flags(mode, address, instance or self.siso_instance,
                          address_kind=self.proxy_address, jobs=jobs)

    def merge_gn_args(self, *layers):
        return gn_args.format_args(gn_args.merge(*layers, order=self.gn_order), self.gn_style)

    def describe(self):
        """The adapter's data as JSON-friendly values"""
        def plain(value):
            if isinstance(value, re.Pattern):
                pattern = value.pattern
                return pattern.decode() if isinstance(pattern, bytes) else pattern
            if isinstance(value, bytes):
                return value.decode()
            if isinstance(value, (tuple, list)):
                return [plain(item) for item in value]
            if isinstance(value, dict):
                return {key: plain(item) for key, item in value.items()}
            return value
        return {field.name: plain(getattr(self, field.name)) for field in dataclasses.fields(self)}
