<!-- Copyright 2026 The Zelium Authors
     You can use, redistribute, and/or modify this source code under
     the terms of the GPL-3.0 license that can be found in the LICENSE file. -->

<!-- zelium: the app icon (branding/svg/icon.svg, which scripts/apply_branding.py puts next to
     this file), where Helium's onboarding shows its own logo. An image rather than inline SVG,
     so that the pages that are mounted at once don't share the drawing's ids. -->
<script lang="ts">
    import lotus from "./lotus.svg";

    type Props = {
        size?: string;
        class?: string;
    };

    const { size = "48px", class: className }: Props = $props();
</script>

<img
    class={["zelium-lotus", className]}
    src={lotus}
    alt=""
    draggable="false"
    style:width={size}
    style:height={size}
/>
