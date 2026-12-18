// Bande NeoPixel : toute la bande affiche une meme couleur selon l'occupation de la
// piscine (WaterBnB) : verte = libre a la location, rouge = occupee.

#ifndef LED_STRIP_H
#define LED_STRIP_H

enum StripColor {
    STRIP_GREEN,   // piscine libre
    STRIP_RED      // piscine occupee (louee ou presence detectee)
};

void led_strip_init();
void led_strip_set_color(StripColor color);

#endif