"""Mattekar regression harness helpers."""

import os

# No test reaches the shared tier chunk store (tools/biome/tier_chunk_store.py): a bake under test
# would read the LAN store, and on the store's writer it would publish fixture chunks to it. A
# test of the store passes its own root.
os.environ["MATTEKAR_TIER_CACHE"] = "off"
