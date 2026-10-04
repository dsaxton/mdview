# mdview

A small **Markdown viewer** with *readable text*, `inline code`, and
[links](https://example.org/docs?a=1&b=2). Entities: &amp; &copy; &#x1F642;.

## Tables

| Feature | Status | Notes |
| :--- | :---: | ---: |
| **Wrapping** | Yes | Long words like abcdefghijklmnopqrstuvwxyz wrap too. |
| Unicode | `UTF-8` | 界面 and café |
| Escaped pipes | a\|b | |

## Structure

3. Ordered item with enough words to demonstrate continuation indentation.
4. Another item
   - Nested **bullet**
   - [x] Finished task
   - [ ] Open task

> A quote with a paragraph that can wrap over several terminal lines.
>
> A second paragraph, with a hard break.  
> This starts on its own line.

---

```c
int main(void) {
    puts("Code retains indentation and long lines; it is deliberately not wrapped.");
}
```
