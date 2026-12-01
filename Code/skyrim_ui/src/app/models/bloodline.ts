/** What a player is (see BloodlineTypes.h in the encoding library; the numbers must match). */
export enum Bloodline {
  None = 0,
  /** A regular vampire, without the Vampire Lord power. */
  Vampire = 1,
  /** A vampire with Dawnguard's Vampire Lord power. */
  VampireLord = 2,
  Werewolf = 3,
}

/** What a player asks another player for. */
export enum BloodGift {
  /** From a vampire or a Vampire Lord: Sanguinare Vampiris. */
  VampireBite = 0,
  /** From a Vampire Lord only: the Vampire Lord power. */
  VampireLordBite = 1,
  /** From a werewolf: Beast Form. */
  WerewolfBlood = 2,
}

export enum BloodlineCloseReason {
  Completed = 0,
  Declined = 1,
  Cancelled = 2,
  Expired = 3,
  Disconnected = 4,
  NotEligible = 5,
  TooFar = 6,
}

/** The gifts a player with this bloodline can give. */
export function giftsOf(bloodline: Bloodline | undefined): BloodGift[] {
  switch (bloodline) {
    case Bloodline.Vampire:
      return [BloodGift.VampireBite];
    case Bloodline.VampireLord:
      return [BloodGift.VampireBite, BloodGift.VampireLordBite];
    case Bloodline.Werewolf:
      return [BloodGift.WerewolfBlood];
    default:
      return [];
  }
}

/** Whether a player with this bloodline can receive the gift (CanReceiveBloodGift in BloodlineTypes.h). */
export function canReceive(bloodline: Bloodline, gift: BloodGift): boolean {
  switch (gift) {
    case BloodGift.VampireBite:
    case BloodGift.WerewolfBlood:
      return bloodline === Bloodline.None;
    case BloodGift.VampireLordBite:
      return bloodline === Bloodline.None || bloodline === Bloodline.Vampire;
    default:
      return false;
  }
}
