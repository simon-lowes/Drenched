#include "MicrophonePermission.h"

#import <AVFoundation/AVFoundation.h>

namespace drenched
{

AppInput::Permission microphonePermission()
{
    switch ([AVCaptureDevice authorizationStatusForMediaType: AVMediaTypeAudio])
    {
        case AVAuthorizationStatusAuthorized:
            return AppInput::Permission::given;

        case AVAuthorizationStatusNotDetermined:
            return AppInput::Permission::notAsked;

        case AVAuthorizationStatusDenied:
        case AVAuthorizationStatusRestricted:
            break;
    }

    return AppInput::Permission::refused;
}

void askForMicrophone (std::function<void (bool given)> answered)
{
    [AVCaptureDevice requestAccessForMediaType: AVMediaTypeAudio
                             completionHandler: ^(BOOL granted)
    {
        // On whatever thread macOS likes.
        const auto given = granted == YES;
        juce::MessageManager::callAsync ([answered, given] { answered (given); });
    }];
}

} // namespace drenched
