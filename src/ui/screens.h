#pragma once
#include "canvas.h"
#include "../display/epaper.h"
#include "../board/rtc.h"

// Telas "soltas" (sem lista) da UI interativa - as telas de lista usam
// o widget Menu (ver ui/menu.h) diretamente de dentro do App. Cada
// funcao desenha e ja aciona epd.displayPart() (refresh parcial, igual
// ao resto do app desde o boot).
namespace Screens {

// Apenas framebuffer, SEM refresh/IO. Permite o primeiro FULL ja com conteudo.
// Estado de voz minimalista: titulo FONT_CLOCK, icone e uma unica dica BODY.
void paintVoiceState(Canvas &canvas, const char *title, const char *hint, bool listening);

// Hora grande + data por extenso + status (bateria, temperatura/umidade
// opcional).
// timeValid=false (RTC nunca sincronizado) mostra "--:--" e omite a data.
void drawHome(Canvas &canvas, EPaperDisplay &epd, const RtcDateTime &now, bool timeValid,
              int batteryPercent, bool showTempHumidity, bool hasTempHumidity, float tempC,
              float humidity);

// title no topo; body com quebra de linha automatica. footerHint opcional
// (linha inferior, ex: "PWR volta").
void drawText(Canvas &canvas, EPaperDisplay &epd, const char *title, const char *body,
              const char *footerHint = nullptr);

void drawAbout(Canvas &canvas, EPaperDisplay &epd);

enum class StateIcon { Activity, Wifi };

// Tela de estado centrada: icone de traco simples + rotulo + detalhe
// opcional + barra de progresso opcional (maxValue <= 0 = sem barra,
// so o icone "vivo").
void drawState(Canvas &canvas, EPaperDisplay &epd, StateIcon icon, const char *label,
               const char *detail = nullptr, int value = 0, int maxValue = 0);

} // namespace Screens
