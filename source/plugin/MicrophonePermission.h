#pragma once

#include "AppInput.h"

namespace drenched
{

/** Whether macOS lets the app hear the computer's audio inputs, which to macOS are all microphones. */
AppInput::Permission microphonePermission();

/** Has macOS ask the person, which it does only once, and hands on the answer on the message thread. */
void askForMicrophone (std::function<void (bool given)> answered);

} // namespace drenched
