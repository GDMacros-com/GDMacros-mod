import json
import os
import re
from datetime import UTC, datetime
from pathlib import Path


ASSET_NAME = "gdmacros.public.geode"
SNAPSHOT = "download-stats-snapshot.json"


def published_packages(pages):
    packages = []
    for page in pages:
        for release in page:
            if release["draft"] or not release["published_at"]:
                continue
            for asset in release["assets"]:
                if asset["name"] == ASSET_NAME and asset["state"] == "uploaded":
                    packages.append({
                        "tag": release["tag_name"],
                        "prerelease": release["prerelease"],
                        "published": release["published_at"],
                        "release_url": release["html_url"],
                        "download_url": asset["browser_download_url"],
                        "bytes": asset["size"],
                        "downloads": asset["download_count"],
                    })
    return sorted(packages, key=lambda version: version["published"], reverse=True)


def discord_time(value, style):
    return f"<t:{int(datetime.fromisoformat(value).timestamp())}:{style}>"


def summary_time(match):
    stamp = datetime.fromtimestamp(int(match[1]), UTC)
    return stamp.strftime("%Y-%m-%d" if match[2] == "D" else "%Y-%m-%d %H:%M UTC")


def field(name, value, inline=False):
    return {"name": name, "value": value, "inline": inline}


def version_rows(packages, previous):
    rows = []
    for package in packages[:7]:
        tag = package["tag"]
        channel = "prerelease" if package["prerelease"] else "release"
        change = ""
        if previous:
            difference = package["downloads"] - previous["versions"].get(tag, 0)
            change = f" ({difference:+,})"
        row = f"[{tag}]({package['download_url']}) · **{package['downloads']:,}**{change} · {channel}"
        if len("\n".join([*rows, row])) > 1024:
            break
        rows.append(row)
    return "\n".join(rows)


def make_embed(packages, snapshot, previous, repository):
    total = snapshot["total"]
    regular = sum(package["downloads"] for package in packages if not package["prerelease"])
    fields = [field("Total downloads", f"**{total:,}**", inline=True)]
    if previous:
        delta = total - previous["total"]
        when = discord_time(previous["observed_at"], "R")
        change = f"**{delta:+,}** since {when}"
    else:
        change = "First snapshot"
    fields.append(field("Download change", change, inline=True))
    fields.append(field("By release type", f"**{regular:,}** regular · **{total - regular:,}** prerelease", inline=True))

    if packages:
        featured = next((package for package in packages if not package["prerelease"]), packages[0])
        size = featured["bytes"] / 1024
        share = featured["downloads"] / total if total else 0
        published = discord_time(featured["published"], "D")
        fields.append(field(
            "Featured Windows release",
            f"**{featured['tag']}** · **{featured['downloads']:,}** downloads ({share:.0%} of total)\n"
            f"**{size:,.0f} KiB** · Published {published}\n"
            f"[Download .geode]({featured['download_url']}) · "
            f"[Release notes]({featured['release_url']})",
        ))
        rows = version_rows(packages, previous)
        if rows:
            fields.append(field("Recent versions", rows))

    return {
        "title": "GD Macros Mod downloads",
        "url": f"https://github.com/{repository}/releases",
        "description": f"**{len(packages)}** Windows packages · {discord_time(snapshot['observed_at'], 'f')}",
        "thumbnail": {"url": f"https://raw.githubusercontent.com/{repository}/main/public/logo.png"},
        "color": 0x3679EC,
        "timestamp": snapshot["observed_at"],
        "footer": {"text": "GitHub downloads can include repeat downloads."},
        "fields": fields,
    }


def main():
    report_dir = Path(os.environ["REPORT_DIR"])
    packages = published_packages(json.loads((report_dir / "releases.json").read_text(encoding="utf-8")))
    previous_path = report_dir / "previous" / SNAPSHOT
    previous = json.loads(previous_path.read_text(encoding="utf-8")) if previous_path.exists() else None
    snapshot = {
        "observed_at": datetime.now(UTC).isoformat(timespec="seconds"),
        "total": sum(package["downloads"] for package in packages),
        "versions": {package["tag"]: package["downloads"] for package in packages},
    }

    users = [value.strip() for value in os.environ["DISCORD_RECIPIENTS"].split(",")]
    if len(set(users)) != 2 or len(users) != 2 or any(not re.fullmatch(r"[0-9]{17,20}", user) for user in users):
        raise SystemExit("Set DISCORD_DOWNLOAD_STATS_MENTIONS to two Discord user IDs.")

    embed = make_embed(packages, snapshot, previous, os.environ["GITHUB_REPOSITORY"])
    payload = {
        "content": " ".join(f"<@{user}>" for user in users),
        "allowed_mentions": {"parse": [], "users": users},
        "embeds": [embed],
    }
    (report_dir / "payload.json").write_text(json.dumps(payload), encoding="utf-8")
    (report_dir / SNAPSHOT).write_text(json.dumps(snapshot), encoding="utf-8")

    with Path(os.environ["GITHUB_STEP_SUMMARY"]).open("a", encoding="utf-8") as summary:
        print(f"## {embed['title']}\n", file=summary)
        for item in embed["fields"]:
            value = re.sub(r"<t:(\d+):([a-zA-Z])>", summary_time, item["value"])
            print(f"### {item['name']}\n\n{value}\n", file=summary)
    print("Validated the download report with two eligible Discord mentions.")


if __name__ == "__main__":
    main()
