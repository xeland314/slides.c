---
logo: ../logo.png
---
# Composición con imágenes
## Las rutas son relativas a este archivo

El logo se indica una vez en el frontmatter y sale en todas las diapositivas.

---

# Texto y foto en columnas
## float=right

<!-- img: float=right, radius=24 -->
![gato](gato.jpg)

- La foto se escribe antes que el texto que la acompaña
- El texto ocupa el ancho que queda y se ajusta solo
- Al pasar el borde inferior de la foto recupera todo el ancho

> "También con citas, tablas y código."

---

# Foto a la izquierda
## float=left, width=30%

<!-- img: float=left, width=30%, radius=24 -->
![gato](gato.jpg)

| Clave | Valor |
| :--- | :--- |
| `float` | `left` o `right` |
| `width` | hasta el 70 % |

```c
int main(void) { return 0; }
```

---

# Varias fotos en fila
## Una sola imagen creada con skills/scripts/tira.py

- C-Slides apila las imágenes: para ponerlas en fila con pie se unen antes
- Sin directiva, la tira se ajusta sola al espacio que queda

![Foto, Nord y Dracula](tira.png)

---

# Foto con texto debajo
## Hay que reservar sitio con height

<!-- img: height=60%, radius=24, caption=true -->
![El pie sale de la descripción, con caption=true](gato.jpg)

Y debajo sigue el texto normal.

---

# Imagen protagonista

<!-- img: fit=cover -->
![gato](gato.jpg)
