# Paper + OpenGL example

`glfw_window.paper` opens an 800x600 GLFW window and clears it with OpenGL.
It uses Paper's C interoperability:

- `<C_IMPORT>` imports GLFW and GL headers.
- `<C_LIB>` links `libglfw` and `libGL`.
- `__C__function<...> name(...);` declares existing C functions.
- `void*` is used for GLFW window/monitor handles.

Requirements:

- GLFW 3 development headers and library.
- OpenGL development headers and library.
- A working display server.

Build/run:

```sh
./paper run examples/opengl/glfw_window.paper
```

If the headers or libraries are not in the default paths:

```sh
./paper run examples/opengl/glfw_window.paper \
    --c-include /opt/glfw/include \
    --c-link -L/opt/glfw/lib \
    --c-link -lglfw
```

On many systems `pkg-config --cflags --libs glfw3` gives the include/link
flags. Pass include directories to `--c-include` and linker flags to
`--c-link`.

This example only calls OpenGL functions exported directly by `libGL`
(`glViewport`, `glClearColor`, `glClear`). Modern OpenGL functions generally
need a loader such as GLAD; pass its headers and object/library through
`<C_IMPORT>`, `--c-include`, and `--c-link`.
