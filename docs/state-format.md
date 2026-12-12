# State format

`getState` (and `IEditController::getState`) writes one chunk, `setState`
(and `setComponentState`) reads it back. All values are little-endian.

The chunk is the plugin's own state plus a small header:

```
offset  size  content
+0      4     tag, ASCII "F2V1"
+4      4     version, currently 2
+8      4     size of the plugin state in bytes
+12     n     plugin state, as written by SaveRestoreState(save = 1)
```

The total size is `12 + size`.

## Restore

1. The tag and version are checked; a mismatch rejects the chunk.
2. The plugin state is copied into a COM `IStream` in memory and handed to
   `SaveRestoreState(save = 0)`.

Nothing else is stored: every value the plugin shows in its editor travels
inside the plugin's own state. Saving a project and reopening it restores the
plugin exactly as it was, including the editor settings. The parameter cache is
rebuilt from the plugin after a restore.

## Compatibility

The format is independent of the wrapped plugin, but the embedded plugin state
is not: a chunk saved with one plugin cannot be loaded into another. Version 1
of the format additionally stored a mode and an amount; those fields were
removed in version 2 and version 1 chunks are rejected.
