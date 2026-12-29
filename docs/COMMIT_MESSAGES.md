# How to write a commit message

DirtRoam uses the following conventions from the [upstream commit guide](https://github.com/organicmaps/organicmaps/blob/master/docs/COMMIT_MESSAGES.md)
as a reference. A useful subject names the affected area and the change, such as
`[ios][carplay] Show the next waypoint on the route`.

1. Separate subject from body with a blank line.
2. Limit the subject line to **80 characters**.
3. Prefix the subject line with one or more affected **subsystem names** in square brackets.

   - [android]
   - [ios]
   - [carplay]
   - [qt]
   - [search]
   - [generator]
   - [strings]
   - [platform]
   - [storage]
   - [transit]
   - [routing]
   - [bookmarks]
   - [3party]
   - [docs]
   - ...
   - See `git log --oneline|egrep -o '\[[0-9a-z]*\]'|sort|uniq -c|sort -nr|less` for ideas.

4. Start a sentence with a capital letter.
5. Do not end the subject line with a period.
6. Do not put "gh-xx", "closes #xxx" in the subject line.
7. Use the imperative mood in the subject line.

   - A properly formed Git commit subject line should always be able to complete
     the following sentence: "If applied, this commit will _/your subject line here/_".

8. Wrap the body to **80 characters** or so.
9. Use the body to explain **what and why** vs. how.
10. Markdown is allowed in the body, but not in the subject line.
11. Link GitHub issues on the last lines:

    - [See tutorial](https://help.github.com/articles/closing-issues-via-commit-messages).

12. Use your real name and real email address.

    - See also [Developer's Certificate of Origin](DCO.md)

A template:

```
    [subsystem] Summarize in 80 characters or less

    More detailed explanatory text, if necessary.
    Wrap it to 80 characters or so.
    In some contexts, the first line is treated as the subject of the
    commit, and the rest of the text as the body.
    The blank line separating the summary from the body is critical
    (unless you omit the body entirely); various tools like `log`,
    `shortlog` and `rebase` can get confused if you run the two together.

    Explain the problem that this commit is solving. Focus on why you
    are making this change as opposed to how (the code explains that).
    Are there side effects or other unintuitive consequences of this
    change? Here's the place to explain them.

    Further paragraphs come after blank lines.

    - Bullet points are okay, too.

    - Typically a hyphen or asterisk is used for the bullet, preceded
      by a single space, with blank lines in between, but conventions
      vary here.

    Fixes: #123
    Closes: #456
    Needed for: #859
    See also: #343, #789
```
