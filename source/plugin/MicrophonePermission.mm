#include "MicrophonePermission.h"

#import <AVFoundation/AVFoundation.h>

namespace drenched
{

AppAudio::Permission microphonePermission()
{
    switch ([AVCaptureDevice authorizationStatusForMediaType: AVMediaTypeAudio])
    {
        case AVAuthorizationStatusAuthorized:
            return AppAudio::Permission::given;

        case AVAuthorizationStatusNotDetermined:
            return AppAudio::Permission::notAsked;

        case AVAuthorizationStatusDenied:
        case AVAuthorizationStatusRestricted:
            break;
    }

    return AppAudio::Permission::refused;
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
