# Onward for macOS

Use CMake 3.22 or newer, Apple Clang with C++20 support and JUCE 8.0.6.
From the Source directory, set JUCE_DIR to the absolute path to the JUCE source tree.

```sh
export JUCE_DIR="/path/to/JUCE"
for target in Standalone AU; do
  cmake -S "$target" -B "build-$target" -DJUCE_DIR="$JUCE_DIR" -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.6 -DCMAKE_BUILD_TYPE=Release
  cmake --build "build-$target" --config Release --target "Study_$target" -j 4
done
app="build-Standalone/Study_artefacts/Release/Standalone/Onward.app"
component="build-AU/Study_artefacts/Release/AU/Onward.component"
cp Standalone/assets/Icon.icns "$app/Contents/Resources/Icon.icns"
codesign --force --timestamp=none --sign - "$app"
codesign --force --timestamp=none --sign - "$component"
```

These commands build local copies. They leave installed software and presets untouched.
