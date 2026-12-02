window.BENCHMARK_DATA = {
  "lastUpdate": 1796204174243,
  "repoUrl": "https://github.com/ZandersAudio/cooked-ears",
  "entries": {
    "ZandersCookedEars DSP": [
      {
        "commit": {
          "author": {
            "email": "152227414+Zanders214@users.noreply.github.com",
            "name": "Dennis Zanders",
            "username": "Zanders214"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "ceef9a1840d0c1071cede43326854ea41fa17ec7",
          "message": "Merge pull request #1 from ZandersAudio/claude/cooked-ears\n\nCooked Ears: ear-fatigue estimate and A/B against earlier snapshots",
          "timestamp": "2026-12-02T10:28:18+01:00",
          "tree_id": "3860e264efae63e610a08e2bdf7a020f737fd772",
          "url": "https://github.com/ZandersAudio/cooked-ears/commit/ceef9a1840d0c1071cede43326854ea41fa17ec7"
        },
        "date": 1796204173562,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "processBlock",
            "value": 5662.963,
            "unit": "ns/block"
          },
          {
            "name": "processBlock comparing",
            "value": 8334.245,
            "unit": "ns/block"
          },
          {
            "name": "DSP load @48k/512",
            "value": 0.078,
            "unit": "%"
          }
        ]
      }
    ]
  }
}