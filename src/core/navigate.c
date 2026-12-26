#include "internal.h"
#include "../../slider.h"

// Paso de una diapositiva a otra y, dentro de cada una, entre sus <!-- pause -->.
// Lo comparten todos los backends.

int slider_step(const Slider *s, int index) {
    return s && index >= 0 && index < s->n_slides ? s->slides[index].step : 0;
}

int slider_steps(const Slider *s, int index) {
    return s && index >= 0 && index < s->n_slides ? s->slides[index].npauses : 0;
}

void slider_set_step(Slider *s, int index, int step) {
    if (!s || index < 0 || index >= s->n_slides) return;
    Slide *sl = &s->slides[index];
    sl->step = step < 0 ? 0 : step > sl->npauses ? sl->npauses : step;
}

// Mostrar u ocultar un trozo es instantáneo: corta la transición en curso
static void show_step(Slider *s, int cur, int step) {
    slider_set_step(s, cur, step);
    s->transition_type = TRANS_NONE;
    s->transition_from = cur;
}

void slider_goto(Slider *s, int *cur, int target) {
    if (!s || s->n_slides <= 0) return;
    if (target < 0) target = 0;
    if (target >= s->n_slides) target = s->n_slides - 1;
    if (target == *cur) {
        show_step(s, target, 0);
        return;
    }
    s->transition_from = *cur;
    s->transition_type = s->slides[target].transition;
    s->slides[target].step = 0;
    *cur = target;
}

int slider_advance(Slider *s, int *cur) {
    if (slider_step(s, *cur) < slider_steps(s, *cur)) {
        show_step(s, *cur, s->slides[*cur].step + 1);
        return 1;
    }
    if (!s || *cur >= s->n_slides - 1) return 0;
    slider_goto(s, cur, *cur + 1);
    return 1;
}

int slider_retreat(Slider *s, int *cur) {
    if (slider_step(s, *cur) > 0) {
        show_step(s, *cur, s->slides[*cur].step - 1);
        return 1;
    }
    if (!s || *cur <= 0) return 0;
    slider_goto(s, cur, *cur - 1);
    s->slides[*cur].step = s->slides[*cur].npauses;   // hacia atrás se llega al final
    return 1;
}
