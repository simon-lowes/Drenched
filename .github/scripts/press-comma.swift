// Presses Command with a comma in a program, which opens the settings of most: press-comma PROCESS_ID.
// Only where this Mac lets programs press keys already; it doesn't ask for that.
import CoreGraphics
import Foundation

guard CommandLine.arguments.count > 1, let process = pid_t (CommandLine.arguments[1]) else { exit (2) }

guard CGPreflightPostEventAccess() else
{
    print ("This Mac doesn't let a program press keys.")
    exit (1)
}

let comma: CGKeyCode = 43

for down in [true, false]
{
    let event = CGEvent (keyboardEventSource: nil, virtualKey: comma, keyDown: down)
    event?.flags = .maskCommand
    event?.postToPid (process)
    usleep (50_000)
}
