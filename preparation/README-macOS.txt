BuzzSetup for macOS 15 or later on Apple Silicon (development preview)

Extract BuzzPrepare-macos-arm64.zip and open BuzzSetup.app. On first launch
it extracts its bundled build sources into a workspace in
~/Library/Application Support/BuzzSetup/builds. It reuses that workspace on
later launches of the same version. Each workspace holds its prepared game
and runtime data. Keep BuzzQuestionStudio.app next to BuzzSetup.app to
open it from within BuzzSetup.

Press Esc in the game to open PC Settings. The menu has General, Display,
Graphics, Controls and Phones tabs. Choose Save Settings to keep changes
after restarting. Esc returns to play.

The game starts in full screen. Use Display > Full Screen or
Control-Command-F to switch between full screen and a window. Use
Phone Buzzers > Host Phone Buzzers, or Control-Command-B, to let phones on
the same network join. Open the address shown in the Phone Buzzers menu
on each phone.

Select your own PS3 disc image or game folder and firmware. For the original
disc, keep Install game update 1.02 unchecked. For 1.02, check it and browse
for the matching PKG or click Check disc and download 1.02. Select Prepare
game, then Play Buzz! when preparation completes.

If tools are missing, select Install macOS build dependencies. Follow the
system prompts to install Xcode Command Line Tools and Homebrew if needed,
then return to BuzzSetup. It installs the remaining build tools and sets up
its local Python environment.

When you prepare from PS3UPDAT.PUP, BuzzSetup downloads the verified system
keys if you haven't selected a key file. You can also browse for one.

The preview uses Metal and the Apple Silicon build profile. It uses checked
NEON paths for the original discs and retains the original processing for
inputs the optimized paths cannot handle. The app bundles use ad hoc
signatures and have no notarization.
Automatic updates are disabled in this preview.

The licenses folder includes Qt and OpenSSL notices. The matching Qt Base
source archive accompanies the CI artifact. OpenSSL is built from the
Homebrew openssl@3 formula (https://formulae.brew.sh/formula/openssl@3).
