// Issue #4278: $fgets must accept any string or integral variable lvalue,
// including an element of a fixed unpacked array (IEEE 1800-2023 21.3.4.2,
// A.8.5 variable_lvalue, 13.5 output actual). A fixed array element arrives
// at the VPI layer as a writable memory word, which the compiletf check
// refused although $sscanf and task output arguments already accept it.

`define CHECK(cond, what) \
  if (!(cond)) begin errors++; $display("FAILED %s", what); end

class holder;
  string s;
endclass

typedef struct {
  string s;
} str_st_t;

module t;
  int errors = 0;
  string ua[2];
  string aa[int];
  string q[$];
  string dy[];
  logic [7:0] ia[2];
  holder h;
  str_st_t st;

  task automatic read_into;
    input string label;
    input int fd;
  endtask

  initial begin
    int fd;
    int n;

    fd = $fopen("fgets_4278_in.txt", "w");
    $fwrite(fd, "hello\nworld\n");
    $fclose(fd);

    // Local string.
    fd = $fopen("fgets_4278_in.txt", "r");
    n = $fgets(st.s, fd);
    $fclose(fd);
    `CHECK(n == 6 && st.s == "hello\n", "struct member");

    // Fixed unpacked array element (the reported failure).
    fd = $fopen("fgets_4278_in.txt", "r");
    n = $fgets(ua[1], fd);
    $fclose(fd);
    `CHECK(n == 6 && ua[1] == "hello\n", "fixed array element");


    // Queue element.
    q.push_back("");
    fd = $fopen("fgets_4278_in.txt", "r");
    n = $fgets(q[0], fd);
    $fclose(fd);
    `CHECK(n == 6 && q[0] == "hello\n", "queue element");

    // Dynamic array element.
    dy = new[1];
    fd = $fopen("fgets_4278_in.txt", "r");
    n = $fgets(dy[0], fd);
    $fclose(fd);
    `CHECK(n == 6 && dy[0] == "hello\n", "dynamic array element");

    // Class property.
    h = new;
    fd = $fopen("fgets_4278_in.txt", "r");
    n = $fgets(h.s, fd);
    $fclose(fd);
    `CHECK(n == 6 && h.s == "hello\n", "class property");

    // Integral array element keeps the byte-exact target width.
    fd = $fopen("fgets_4278_in.txt", "r");
    n = $fgets(ia[1], fd);
    $fclose(fd);
    `CHECK(n == 1 && ia[1] == 8'h68, "integral array element");

    if (errors != 0) $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end
endmodule
