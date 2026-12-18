## Summary

<!-- What does this change and why? -->

### Testing

<!-- How was this verified? Include commands run and the result.
     For rendering changes, state whether Vulkan validation layers ran clean and attach
     before/after screenshots if the output changed. -->

- [ ] Unit tests pass (`ctest --test-dir build --output-on-failure`)
- [ ] Headless smoke test passes (`--headless --screenshot`)
- [ ] Vulkan validation layers clean (if rendering/Vulkan code changed)
- [ ] Benchmarks re-measured and documented (if performance paths changed)
- [ ] Docs updated (README / ARCHITECTURE / BENCHMARKING / RENDERDOC as applicable)
- [ ] Pre-commit hooks pass (`pre-commit run --all-files`)
