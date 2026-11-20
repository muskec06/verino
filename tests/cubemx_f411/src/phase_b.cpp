// CubeMX-mode coverage of the phase B classes on the handles the .ioc configures: POT on hadc1, DIM on
// TIM2 CH3 (PWM Generation), ENC_A / ENC_B on TIM3 (Encoder Mode). They start with the other Core
// objects before VR_APP(); the weather app itself stays unchanged.
#include <verino.h>
#include "pins.h"

vr::AnalogIn pot{pins::POT};
vr::Pwm dim{pins::DIM};
vr::Encoder knob{pins::ENC_A, pins::ENC_B};
