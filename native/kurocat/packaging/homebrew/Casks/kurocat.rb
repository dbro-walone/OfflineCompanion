cask "kurocat" do
  version "1.9.2"
  sha256 "99433e7f128f083beffeaa76cdf02911048f499426afbb371113f99e913e46f6"

  url "https://github.com/chanke17/KuroCat/releases/download/v#{version}/KuroCat-macOS-universal.zip"
  name "KuroCat"
  desc "Native Swift/CoreGraphics desktop keyboard pet mirroring real-time input"
  homepage "https://kurocat.cc/"

  livecheck do
    url :url
    strategy :github_latest
  end

  depends_on :macos

  app "KuroCat.app"

  zap trash: [
    "~/Library/Application Support/KuroCat",
    "~/Library/LaunchAgents/com.chanke.kurocat.plist",
    "~/Library/Preferences/com.chanke.kurocat.plist",
  ]
end
