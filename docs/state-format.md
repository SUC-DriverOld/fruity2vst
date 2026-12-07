# State format

`getState` (and `IEditController::getState`) writes one chunk, `setState`
(and `setComponentState`) reads it back. All values are little-endian.

```
offset  size  content
+0      4     tag, ASCII "F2V1"
+4      4     version, currently 1
+8      4     mode, 0 .. F2V_PRESET_COUNT-1
+12     4     amount, float 0..1
+16     4     size of the plugin state in bytes
+20     n     plugin state, as written by SaveRestoreState(save = 1)
```

The total size is `20 + size`.

## Restore

1. The tag is checked; a mismatch rejects the chunk.
2. The plugin state is copied into a COM `IStream` in memory and handed to
   `SaveRestoreState(save = 0)`.
3. The mode is applied (through the preset entry point, if configured).
4. The amount is sent to the plugin.

Mode and amount are clamped to their valid ranges; out-of-range or NaN values
for amount fall back to 0.

## Compatibility

The format is independent of the wrapped plugin, but the embedded plugin state
is not: a chunk saved with one plugin cannot be loaded into another. Changing
`F2V_PRESET_COUNT` between versions is safe as long as stored modes stay below
the new count.
