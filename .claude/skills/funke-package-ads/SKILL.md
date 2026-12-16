---
name: funke-package-ads
description: "Use the Funke.Ads package from C#: Google AdMob banner, interstitial and rewarded ads on Android, the GDPR consent form, test ads, simulated ads in the editor, ad events and the Android build profile setting for the AdMob app id. Use when a mobile game should show ads or a rewarded-ad button, when ads do not load or show, and to know on which platforms ads exist at all."
---

# Funke.Ads

## Install and state

- Not published. Source version 1.0.0 in the Funke-PackageRegistry repository, `packages/Funke.Ads/`. Install the folder from disk (`funke-packages-guide`) and tell the user that the game depends on an unpublished package.
- C# on the game side, namespace `Funke.Ads`, static class `Ads`. The package also carries a Java plugin, an Android manifest and the Maven dependencies `play-services-ads:25.5.0` and `user-messaging-platform:4.0.0`; Android builds add them automatically. The first Android build downloads them.
- No module needed.

## Where ads exist

| Where | Result |
|---|---|
| Android build | real AdMob SDK |
| Editor, and desktop builds that are not Release | simulated: placeholder overlays with the same events (`Ads.IsSimulated`) |
| iOS, Web, desktop Release | no ads: `Ads.IsSupported` is false and loads fail, so the game takes its no-ad path |

Development builds and the editor replace your ad unit ids with Google's test units (`Ads.IsUsingTestAds`). Release builds show real ads. `AdsConfig.UseTestAds` overrides this.

## Setup

1. Create the app and ad units in AdMob.
2. Put the app id into the Android build profile: `"platformOptions": { "admobAppId": "ca-app-pub-...~..." }`. Without it the build uses Google's sample app id, which only serves test ads.
3. Use ad unit ids (`ca-app-pub-.../...`) in code. `TestAdUnits.Banner`, `TestAdUnits.Interstitial`, `TestAdUnits.Rewarded` are Google's sample units.

## API

| Member | Meaning |
|---|---|
| `Ads.Initialize(AdsConfig? config = null)` | shows the consent form where required, then starts the SDK. Calling it again raises `Initialized` again on the next frame |
| `event Action Initialized`, `IsInitialized` | loads requested earlier run once it fires |
| `Ads.LoadInterstitial(adUnitId)`, `IsInterstitialReady` | |
| `bool Ads.ShowInterstitial(Action? onClosed = null)` | false and no ad when none is ready, one is showing or the cooldown runs; `onClosed` then does not run |
| `Ads.LoadRewarded(adUnitId)`, `IsRewardedReady` | |
| `bool Ads.ShowRewarded(Action<AdReward> onReward, Action? onClosed = null)` | `onReward` runs before the ad closes; `onClosed` runs rewarded or not. `onReward` must not be null |
| `Ads.ShowBanner(adUnitId, BannerPosition position = Bottom, BannerSize size = Adaptive)`, `HideBanner()` | a banner stays across scenes until hidden |
| `IsBannerVisible`, `BannerHeight` (screen pixels, valid after `BannerLoaded`) | keep UI clear of the banner |
| `IsShowingFullScreenAd` | |
| `Ads.Consent` | `ConsentInfo(Status, CanRequestAds, PrivacyOptionsRequired)` |
| `Ads.ShowPrivacyOptions()`, `ResetConsent()` | |
| `Ads.SetMuted(bool)`, `OpenAdInspector()` | |
| Events | `ConsentChanged`, `BannerLoaded`, `BannerFailedToLoad(AdError)`, `Loaded(AdFormat)`, `FailedToLoad(AdFormat, AdError)`, `FullScreenAdShown(AdFormat)`, `FullScreenAdClosed(AdFormat)`, `RewardEarned(AdReward)`, `Clicked(AdFormat)`, `PaidEvent(AdRevenue)` |

Types: `AdFormat` (`Banner`, `Interstitial`, `Rewarded`), `BannerPosition` (`Bottom`, `Top`), `BannerSize` (`Adaptive`, `Standard`, `Large`, `MediumRectangle`, `Leaderboard`), `AdReward(Type, Amount)`, `AdError(Code, Message)`, `AdRevenue(Format, ValueMicros, CurrencyCode, Precision)` with `Value`, `ConsentStatus` (`Unknown`, `NotRequired`, `Required`, `Obtained`).

`AdsConfig` properties: `UseTestAds` (`bool?`), `TestDeviceIds`, `RequestConsent` (true), `DebugGeography` (`ConsentDebugGeography.Disabled` or `EEA`), `TagForChildDirectedTreatment` (`bool?`), `TagForUnderAgeOfConsent` (`bool?`), `MaxAdContentRating` (`Unspecified`, `G`, `PG`, `T`, `MA`), `MuteAds`, `AutoReload` (true), `InterstitialCooldownSeconds` (0 means no limit).

## Example

```csharp
using Funke;
using Funke.Ads;

public class AdsFlow : EntityScript
{
    private const string InterstitialUnit = "ca-app-pub-1234567890123456/1111111111";
    private const string RewardedUnit = "ca-app-pub-1234567890123456/2222222222";

    public int Coins;

    public override void OnStart()
    {
        Ads.Initialized += OnAdsReady;
        Ads.FullScreenAdShown += OnAdShown;
        Ads.FullScreenAdClosed += OnAdClosed;
        Ads.Initialize(new AdsConfig { InterstitialCooldownSeconds = 60 });
    }

    public override void OnDestroy()
    {
        Ads.Initialized -= OnAdsReady;
        Ads.FullScreenAdShown -= OnAdShown;
        Ads.FullScreenAdClosed -= OnAdClosed;
    }

    private void OnAdsReady()
    {
        Ads.LoadInterstitial(InterstitialUnit);
        Ads.LoadRewarded(RewardedUnit);
    }

    // Between levels. Continue right away when no ad was shown.
    public void LevelFinished(string nextScene)
    {
        if (!Ads.ShowInterstitial(onClosed: () => SceneManager.LoadScene(nextScene)))
            SceneManager.LoadScene(nextScene);
    }

    // Show the button only while this is true.
    public bool CanWatchForCoins => Ads.IsRewardedReady;

    public void WatchForCoins() => Ads.ShowRewarded(reward => Coins += 50);

    private void OnAdShown(AdFormat format) => Time.TimeScale = 0f;
    private void OnAdClosed(AdFormat format) => Time.TimeScale = 1f;
}
```

## Rules

- Call `Ads.Initialize` once early and wait for `Initialized`. It is safe to call in every scene.
- Always handle the `false` return of `ShowInterstitial` and `ShowRewarded`; the game must go on without an ad. Never wait for `onClosed` when the call returned false.
- Grant the reward in `onReward`, not in `onClosed`.
- After a full-screen ad closes, the next one loads by itself and failed loads retry with back-off (`AutoReload`). Error code 3 means no ad is available right now, which is normal for new ad units.
- Pause gameplay and music between `FullScreenAdShown` and `FullScreenAdClosed`.
- Show interstitials at natural breaks only, never during play.
- Unsubscribe static events in `OnDestroy`. Static state is reset when Play mode stops in the editor.
- GDPR: while `Ads.Consent.PrivacyOptionsRequired` is true, the menu needs a privacy button that calls `Ads.ShowPrivacyOptions()`. Create the consent form once in AdMob under Privacy and messaging.
- Games for children: set `TagForChildDirectedTreatment = true` and `MaxAdContentRating = MaxAdContentRating.G`.
- Do not click live ads on your own devices. Use test ads or add the device to `TestDeviceIds`.
- A simulated ad in the editor proves the game flow only. Real loading, consent and revenue need a run on an Android phone.

## Limits

- Android only for real ads. No iOS ads, no Web ads, no desktop ads.
- AdMob only. No mediation setup from code, no other ad networks.
- Formats: banner, interstitial, rewarded. No app open ads, native ads or rewarded interstitials.
- One interstitial slot and one rewarded slot at a time.
- No in-app purchases and no "remove ads" logic; keep that flag in the game's own save data.
- Store publishing steps (declaring ads, Data safety form, `app-ads.txt`) are manual; see the package `README.md`.

Source: Funke-PackageRegistry repository, `packages/Funke.Ads/` (`README.md`, `Source/Ads.cs`, `Source/AdTypes.cs`, `funke-package.lua`). Shipping an Android build: `funke-script-platform`.
