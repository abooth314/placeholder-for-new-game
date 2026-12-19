// Original 2.5.6.69546 ADT fan banks; accepted wet-mask data is separate and unchanged.
// Full source banks through two dry cell rings; shared vertex weights fade across two further rings.
constexpr int bank_first_col=3715, bank_first_row=3782, bank_columns=283, bank_rows=140;
const LandscapeTable<double,4> bank_bounds{"coppermere/bank_survey/bank_bounds"};
const LandscapeTable<BankCell,5275> bank_cells{"coppermere/bank_survey/bank_cells"};
