# The shared renderer: shaders through librashader, bezels, the BTREmu overlay. Emulators reach it through
# libbtremurendererloader at run time; the preload, window shim and Vulkan layer and stand-in link it.
{ lib, stdenv, btrcBuild, librashader, libpng, writeText, rendererRoot, vulkan-headers, libglvnd, moltenvk }:

let
  rendererSource = lib.fileset.toSource {
    root = rendererRoot;
    fileset = rendererRoot;
  };
  rendererHeader = import (rendererRoot + "/btremu_render_header.nix") { inherit writeText; };
in
stdenv.mkDerivation {
  pname = "btremu-renderer";
  version = "3";
  src = rendererSource;
  dontConfigure = true;
  allowSubstitutes = false;  # compiled by BTREmu, never a cache binary
  strictDeps = true;
  nativeBuildInputs = [ btrcBuild ];
  buildInputs = [ librashader libpng vulkan-headers ]
    ++ lib.optionals stdenv.hostPlatform.isLinux [ libglvnd ]
    ++ lib.optionals stdenv.hostPlatform.isDarwin [ moltenvk ];

  buildPhase = ''
    export HOME="$TMPDIR"
    chmod -R u+w .
    rm -rf build probe/build cursor/build
    cp ${rendererHeader} btremu_renderer.h
    cp ${rendererHeader} native/btremu_renderer.h

    # Build the pure-BTRC v2 math library (`BtrEmuRenderer`) as a static archive and header.
    btrc-build build . --as static --store "$TMPDIR/store" --jobs "''${NIX_BUILD_CORES:-1}"
    btrc_lib_dir=$(find build/lib -mindepth 1 -maxdepth 1 -type d | head -n 1)
    test -f "$btrc_lib_dir/libBtrEmuRenderer.a"
    test -f "$btrc_lib_dir/BtrEmuRenderer.h"

    $CC -c native/librashader_gl.c -o librashader_gl.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function \
      -DLIBRA_RUNTIME_OPENGL=1 -I. -Inative -I${librashader}/include
    $CC -c native/renderer_image.c -o renderer_image.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function \
      -I. -Inative -I${libpng.dev}/include
    $CC -c native/btremu_renderer_unity.c -o btremu_renderer_unity.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function \
      -DBTREMU_USE_BTRC_MATH=1 -DLIBRA_RUNTIME_OPENGL=1 -I. -Inative -I"$btrc_lib_dir" -I${librashader}/include
  '' + (if stdenv.hostPlatform.isDarwin then ''
    printf '%s\n' _btremu_render_context_invalidate_gl _btremu_render_game_gl _btremu_render_post_ui_gl _btremu_render_passthrough_gl > exports.txt
    $CC -dynamiclib btremu_renderer_unity.o librashader_gl.o renderer_image.o "$btrc_lib_dir/libBtrEmuRenderer.a" \
      -L${librashader}/lib -Wl,-rpath,${librashader}/lib -lrashader \
      -L${libpng}/lib -Wl,-rpath,${libpng}/lib -lpng \
      -framework OpenGL -lpthread -lm \
      -install_name "$out/lib/libbtremurenderer.dylib" \
      -Wl,-exported_symbols_list,"$PWD/exports.txt" \
      -o libbtremurenderer.dylib

    # DYLD_INSERT_LIBRARIES shim for standalone emulators: fullscreen on the frontend's Space, and an
    # OpenGL emulator (Dolphin) composed at -[NSOpenGLContext flushBuffer].
    $CC -c native/preload/btremu_window_unity.c -o btremu_window.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function \
      -Wno-incompatible-function-pointer-types -I. -Inative -Inative/preload
    $CC -dynamiclib -Wl,-init,_btremu_window_load -Wl,-exported_symbols_list,/dev/null -install_name "$out/lib/libbtremuwindow.dylib" \
      btremu_window.o -L. -lbtremurenderer -framework AppKit -framework CoreFoundation -lobjc -o libbtremuwindow.dylib

    # Stand-in for MoltenVK: Vulkan emulators compose at present (they load MoltenVK directly, never a layer).
    $CC -c native/vulkan/btremu_vulkan_metal_unity.c -o btremu_vulkan_metal.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function \
      -Wno-incompatible-pointer-types -Wno-incompatible-function-pointer-types -DVK_USE_PLATFORM_METAL_EXT -I. -Inative -Inative/preload -Inative/vulkan
    aliases=""
    for entry in GetInstanceProcAddr GetDeviceProcAddr CreateInstance DestroyInstance CreateDevice DestroyDevice CreateSwapchainKHR DestroySwapchainKHR QueuePresentKHR GetDeviceQueue GetDeviceQueue2; do
      aliases="$aliases -Wl,-alias,_btremu_vk$entry,_vk$entry"
    done
    $CC -dynamiclib btremu_vulkan_metal.o -L. -lbtremurenderer $aliases -Wl,-reexport_library,${moltenvk}/lib/libMoltenVK.dylib \
      -install_name "$out/lib/btremu-vulkan/libvulkan.dylib" -o libbtremuvulkan.dylib

    # The same stand-in for an app that bundles its own MoltenVK (Ryujinx): placed as its libMoltenVK.dylib,
    # it re-exports the original renamed beside it.
    cp ${moltenvk}/lib/libMoltenVK.dylib libMoltenVK.real.dylib
    chmod u+w libMoltenVK.real.dylib
    install_name_tool -id @loader_path/libMoltenVK.real.dylib libMoltenVK.real.dylib
    $CC -dynamiclib btremu_vulkan_metal.o -L. -lbtremurenderer $aliases -Wl,-reexport_library,libMoltenVK.real.dylib \
      -install_name @loader_path/libMoltenVK.dylib -o libbtremuvulkan-beside.dylib
  '' else ''
    cat > exports.map <<'MAP'
    { global: btremu_render_context_invalidate_gl; btremu_render_game_gl; btremu_render_post_ui_gl; btremu_render_passthrough_gl; local: *; };
    MAP
    $CC -shared btremu_renderer_unity.o librashader_gl.o renderer_image.o "$btrc_lib_dir/libBtrEmuRenderer.a" \
      -L${librashader}/lib -Wl,-rpath,${librashader}/lib -lrashader \
      -L${libpng}/lib -Wl,-rpath,${libpng}/lib -lpng \
      -lpthread -ldl -lm \
      -Wl,-soname,libbtremurenderer.so -Wl,-z,defs -Wl,--version-script="$PWD/exports.map" \
      -o libbtremurenderer.so

    # LD_PRELOAD shim for SDL2 + OpenGL emulators: composes at SDL_GL_SwapWindow.
    $CC -c native/preload/btremu_preload_unity.c -o btremu_preload.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function \
      -D_GNU_SOURCE -I. -Inative -Inative/preload
    cat > preload.map <<'MAP'
    { global: SDL_GL_SwapWindow; eglSwapBuffers; glXSwapBuffers; XIQueryPointer; local: *; };
    MAP
    $CC -shared -Wl,-soname,libbtremupreload.so -Wl,--version-script=preload.map \
      btremu_preload.o -L. -Wl,-rpath,$out/lib -lbtremurenderer -ldl -o libbtremupreload.so

    # LD_PRELOAD shim for Xcursor-themed emulators that unhide with XUndefineCursor / None (wxGTK/Cemu).
    $CC -c native/preload/btremu_cursor_preload_unity.c -o btremu_cursor_preload.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function \
      -D_GNU_SOURCE -I. -Inative -Inative/preload
    cat > cursor_preload.map <<'MAP'
    { global: XDefineCursor; XUndefineCursor; XIDefineCursor; XIUndefineCursor; local: *; };
    MAP
    $CC -shared -Wl,-soname,libbtremucursor.so -Wl,--version-script=cursor_preload.map \
      btremu_cursor_preload.o -ldl -o libbtremucursor.so

    # Vulkan layer for Vulkan emulators: composes into the swapchain image at present.
    $CC -c native/vulkan/btremu_vulkan_layer_unity.c -o btremu_vulkan_layer.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function \
      -Wno-incompatible-pointer-types -D_GNU_SOURCE -I. -Inative -Inative/preload -Inative/vulkan
    cat > vulkan.map <<'MAP'
    { global: btremu_vkGetInstanceProcAddr; btremu_vkGetDeviceProcAddr; btremu_touch_unmap; btremu_pointer_sample; local: *; };
    MAP
    $CC -shared -Wl,-soname,libbtremuvulkan.so -Wl,--version-script=vulkan.map \
      btremu_vulkan_layer.o -L. -Wl,-rpath,$out/lib -lbtremurenderer -lEGL -ldl -o libbtremuvulkan.so
  '');

  installPhase = ''
    mkdir -p "$out/include" "$out/lib"
    cp ${rendererHeader} "$out/include/btremu_renderer.h"
  '' + (if stdenv.hostPlatform.isDarwin then ''
    cp libbtremurenderer.dylib "$out/lib/libbtremurenderer.dylib"
    cp libbtremuwindow.dylib "$out/lib/libbtremuwindow.dylib"
    mkdir -p "$out/lib/btremu-vulkan"
    cp libbtremuvulkan.dylib "$out/lib/btremu-vulkan/libvulkan.dylib"
    mkdir -p "$out/lib/btremu-vulkan/beside"
    cp libbtremuvulkan-beside.dylib "$out/lib/btremu-vulkan/beside/libMoltenVK.dylib"
    ln -s libbtremurenderer.dylib "$out/lib/libbtremurenderer.so"  # one BTREMU_RENDERER_LIBRARY path on every platform
  '' else ''
    cp libbtremurenderer.so "$out/lib/libbtremurenderer.so"
    cp libbtremupreload.so "$out/lib/libbtremupreload.so"
    cp libbtremucursor.so "$out/lib/libbtremucursor.so"
    cp libbtremuvulkan.so "$out/lib/libbtremuvulkan.so"
    mkdir -p "$out/share/vulkan/explicit_layer.d"
    cat > "$out/share/vulkan/explicit_layer.d/btremu_compositor.json" <<JSON
    {
      "file_format_version": "1.0.0",
      "layer": {
        "name": "VK_LAYER_BTREMU_compositor",
        "type": "GLOBAL",
        "library_path": "$out/lib/libbtremuvulkan.so",
        "api_version": "1.3.0",
        "implementation_version": "1",
        "description": "BTREmu bezels and shaders, drawn into the swapchain image at present",
        "functions": { "vkGetInstanceProcAddr": "btremu_vkGetInstanceProcAddr", "vkGetDeviceProcAddr": "btremu_vkGetDeviceProcAddr" }
      }
    }
    JSON
  '');

  doInstallCheck = true;
  installCheckPhase = ''
  '' + lib.optionalString (!stdenv.hostPlatform.isDarwin) ''
    nm -D --defined-only "$out/lib/libbtremurenderer.so" | awk '{ print $3 }' | sort > actual
    printf '%s\n' btremu_render_context_invalidate_gl btremu_render_game_gl btremu_render_post_ui_gl btremu_render_passthrough_gl | sort > expected
    cmp expected actual
  '' + ''
    # Build and run the ISO C11 renderer core + pure-BTRC math contracts.
    btrc_lib_dir=$(find build/lib -mindepth 1 -maxdepth 1 -type d | head -n 1)
    $CC tests/renderer_contracts.c "$btrc_lib_dir/libBtrEmuRenderer.a" \
      -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function \
      -DBTREMU_USE_BTRC_MATH=1 -I. -Inative -I"$btrc_lib_dir" -lm -o ./renderer_contracts
    ./renderer_contracts
    # Build and run the pure-BTRC v2 loader probe against the committed loader C source.
    cp loader/generated/btremu_renderer_loader.c probe/btremu_renderer_loader.c
    btrc-build build probe --store "$TMPDIR/store" --jobs "''${NIX_BUILD_CORES:-1}"
    probe_bin=$(find probe/build/bin -mindepth 2 -maxdepth 2 -type f -name BtrEmuLoaderProbe | head -n 1)
    test "$(BTREMU_RENDERER_LIBRARY="$out/lib/libbtremurenderer.so" "$probe_bin")" = "-1"
    test "$(BTREMU_RENDERER_LIBRARY=/nonexistent/libbtremurenderer.so "$probe_bin" 2>/dev/null)" = "0"
  '';

  passthru = { abi = 3; header = rendererHeader; };
  meta.description = "BTREmu direct in-process OpenGL renderer";
}
